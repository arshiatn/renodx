# Whether the add-on's soldier and grass shaders (motion_unit_*.vs, motion_grass_*.vs) come to SV_Position in the same sums as the
# game's: its colour pass meets the prepass's depth with EQUAL, and one sum in another order is another last bit. Both listings (fxc's)
# are followed step by step into one expression for each part of SV_Position and compared. a * b and a + b may change sides, whole
# numbers' sums their order; the parts of a dot product may not: the card adds them in their order. A step `precise` in one and not in the
# other is another step: the card may fuse it with its neighbour.
#   python -I position_sums.py <folder with the game's 0x<hash>.vs_5_0.cso, not in the repository> [--fault]
# --fault: the grass's place taken times the camera's rows in another order, the soldiers' without `precise`; the run must fail, all 20. Exit 0: all the same.
import glob, os, re, subprocess, sys, tempfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
SOURCE = os.path.join(ROOT, 'src', 'games', 'twromeremastered')
FXC = os.path.join(ROOT, 'bin', 'fxc.exe')
PARTS = 'xyzw'
PLAIN = {'min', 'max', 'eq', 'ne', 'ieq', 'ine', 'and', 'or', 'xor', 'imul', 'add'}  # two sides that may change places
ORDERED = {'div', 'ge', 'lt', 'ult', 'ilt', 'ige', 'uge', 'ushr', 'ishl', 'movc', 'ubfe', 'log', 'exp', 'sqrt', 'rsq', 'frc', 'utof', 'itof', 'ftou',
           'ftoi', 'round_ni', 'round_z', 'round_ne', 'not'}
SUMS = {'mul', 'add', 'mad', 'dp2', 'dp3', 'dp4'}
SEARCH = {'loop', 'endloop', 'break', 'breakc_nz', 'breakc_z', 'continue', 'continuec_nz', 'continuec_z'}  # last frame's row: no part of the place

nodes, keys = [], {}


def node(*key):
    if key not in keys:
        keys[key] = len(nodes)
        nodes.append(key)
    return keys[key]


def pair(a, b):
    return (a, b) if a <= b else (b, a)


def product(a, b):  # -x * y and x * -y are the same bits
    sign = 0
    sides = []
    for side in (a, b):
        kind = nodes[side]
        if kind[0] == 'neg':
            side, sign = kind[1], 1 - sign
        elif kind[0] == 'l' and int(kind[1], 16) >> 31:
            side, sign = node('l', '0x%08x' % (int(kind[1], 16) & 0x7FFFFFFF)), 1 - sign
        sides.append(side)
    return pair(*sides) + (sign,)


def whole_sum(*terms):  # whole numbers: any order, the same value
    flat = []
    for term in terms:
        flat += nodes[term][1:] if nodes[term][0] == 'sum' else (term,)
    return node('sum', *sorted(flat))


def split(text):
    parts, depth, current = [], 0, ''
    for c in text:
        depth += (c == '(') - (c == ')')
        if c == ',' and depth == 0:
            parts.append(current.strip())
            current = ''
        else:
            current += c
    return parts + [current.strip()] if current.strip() else parts


def position(listing):
    lines = [line.strip() for line in listing.splitlines()]
    lines = [line for line in lines[lines.index('vs_5_0') + 1:] if line and not line.startswith(('dcl_', '//'))]
    registers, outputs, stack, returned, early = {}, {}, [], False, []

    def read(argument, part):
        negative = argument.startswith('-')
        argument = argument.lstrip('-')
        absolute = argument.startswith('|')
        argument = argument.strip('|')
        if argument.startswith('l('):
            values = [value.strip() for value in argument[2:-1].split(',')]
            value = (values * 4 if len(values) == 1 else values)[PARTS.index(part)]
            value = node('l', value if value.startswith('0x') else '0x%08x' % (int(value) & 0xFFFFFFFF))
        else:
            name, swizzle = re.fullmatch(r'([a-z]+\d*(?:\[\d+\])?)(?:\.([xyzw]+))?', argument).groups()
            swizzle = swizzle or PARTS
            of = (swizzle * 4 if len(swizzle) == 1 else swizzle)[PARTS.index(part)]
            value = registers.get((name, of), node('undefined')) if name[0] == 'r' else node('in', name, of)
        if absolute: value = node('abs', value)
        return node('neg', value) if negative else value

    def join(condition, yes, no):
        none = node('undefined')
        return {key: yes.get(key, none) if yes.get(key, none) == no.get(key, none) else node('if', condition, yes.get(key, none), no.get(key, none))
                for key in {**yes, **no}}

    for line in lines:
        offset = re.search(r'aoffimmi_indexable\((-?\w+),(-?\w+)', line)
        line = re.sub(r'\((structured_buffer|texture2d)[^)]*\)\([^)]*\)(_uint)?', '', re.sub(r'aoffimmi_indexable\([^)]*\)', 'aoffimmi', line))
        op, rest = re.match(r'(\S+)\s*(.*)', line).groups()
        op = re.sub(r'_indexable.*', '', op)
        marks = re.search(r'\[precise(?:\((\w+)\))?\]', rest)
        marks = (marks.group(1) or PARTS) if marks else ''
        a = split(re.sub(r'\[precise[^\]]*\]\s*', '', rest))
        held = op.endswith('_sat')
        op = op.removesuffix('_sat')
        if op in ('if_nz', 'if_z'):
            stack.append([node(op, read(a[0], 'x')), dict(registers), dict(outputs), None, None])
        elif op == 'else':
            stack[-1][3:5] = [registers, outputs]
            registers, outputs = dict(stack[-1][1]), dict(stack[-1][2])
        elif op == 'endif':
            condition, registers_before, outputs_before, registers_yes, outputs_yes = stack.pop()
            if registers_yes is None:  # no else
                registers_yes, outputs_yes, registers, outputs = registers, outputs, registers_before, outputs_before
            if returned:  # from here on only the way without it
                early.append((condition, outputs_yes))
                returned = False
            else:
                registers, outputs = join(condition, registers_yes, registers), join(condition, outputs_yes, outputs)
        elif op == 'ret':
            if not stack: break
            returned = True
        elif op not in SEARCH:
            made = {}

            def put(target, make):
                if target != 'null':
                    name, mask = target.split('.')
                    for part in mask:
                        value = node('sat', make(part)) if held else make(part)
                        made[name, part] = node('precise', value) if op in SUMS and part in marks else value

            def of(index, part): return read(a[index], part)
            if op == 'mov': put(a[0], lambda c: of(1, c))
            elif op == 'mul': put(a[0], lambda c: node('mul', *product(of(1, c), of(2, c))))
            elif op == 'mad': put(a[0], lambda c: node('mad', *product(of(1, c), of(2, c)), of(3, c)))
            elif op == 'iadd': put(a[0], lambda c: whole_sum(of(1, c), of(2, c)))
            elif op == 'imad': put(a[0], lambda c: whole_sum(node('imul', *pair(of(1, c), of(2, c))), of(3, c)))
            elif op == 'imul': put(a[1], lambda c: node('imul', *pair(of(2, c), of(3, c))))
            elif op in PLAIN: put(a[0], lambda c: node(op, *pair(of(1, c), of(2, c))))
            elif op in ORDERED: put(a[0], lambda c: node(op, *[of(index, c) for index in range(1, len(a))]))
            elif op in ('dp2', 'dp3', 'dp4'): put(a[0], lambda c: node(op, *[pair(of(1, p), of(2, p)) for p in PARTS[:int(op[2])]]))
            elif op == 'sincos':
                put(a[0], lambda c: node('sin', of(2, c)))
                put(a[1], lambda c: node('cos', of(2, c)))
            elif op == 'udiv':
                put(a[0], lambda c: node('quotient', of(2, c), of(3, c)))
                put(a[1], lambda c: node('rest', of(2, c), of(3, c)))
            else:
                slot, swizzle = a[{'ld_structured': 3}.get(op, 2)].split('.')

                def picked(c): return swizzle[PARTS.index(c)]
                if op == 'ld_structured':
                    put(a[0], lambda c: node('row', slot, of(1, 'x'), int(a[2][2:-1], 0) // 4 + PARTS.index(picked(c))))
                elif op == 'resinfo': put(a[0], lambda c: node('size', slot, picked(c)))
                elif op == 'sample_l': put(a[0], lambda c: node('sample', slot, of(1, 'x'), of(1, 'y'), of(4, 'x'), picked(c)))
                elif op in ('ld', 'ld_aoffimmi'):
                    put(a[0], lambda c: node('load', slot, of(1, 'x'), of(1, 'y'), of(1, 'w'), offset.groups() if offset else (), picked(c)))
                else: raise SystemExit('a step this script does not know: ' + line)
            for (name, part), value in made.items(): (outputs if name[0] == 'o' else registers)[name, part] = value
    result = [outputs['o0', part] for part in PARTS]
    for condition, outputs_yes in reversed(early):
        result = [node('if', condition, outputs_yes['o0', part], value) for part, value in zip(PARTS, result)]
    return result


def fxc(*words):
    with tempfile.TemporaryDirectory(dir=os.environ.get('TEMP')) as folder:
        listing = os.path.join(folder, 'a.asm')
        done = subprocess.run([FXC, '/nologo', *words[:-1], '/Lx', '/Fc', listing, words[-1]], capture_output=True, text=True)
        if done.returncode != 0: raise SystemExit(done.stdout + done.stderr)
        return open(listing).read()


game_folder, fault = sys.argv[1], '--fault' in sys.argv
other = 0
for path in sorted(glob.glob(os.path.join(SOURCE, 'motion_unit_*.vs_5_0.hlsl')) + glob.glob(os.path.join(SOURCE, 'motion_grass_*.vs_5_0.hlsl'))):
    shader = re.search(r'_([0-9A-F]{8})\.', path).group(1)
    text = path
    if fault and 'grass' in path:
        source = open(path).read()
        term = r'asfloat\(r\d\.\w{4}\) \* g_camera_rows\[%d\]\.xyzw|g_camera_rows\[%d\]\.xyzw \* asfloat\(r\d\.\w{4}\)'
        rows = [re.search(term % (row, row), source) for row in (8, 10)]
        if None in rows: raise SystemExit('the fault\'s text is not there')
        text = os.path.join(SOURCE, 'motion_fault_%d.tmp' % os.getpid())
        with open(text, 'w') as file:
            file.write(source[:rows[0].start()] + rows[1].group() + source[rows[0].end():rows[1].start()] + rows[0].group() + source[rows[1].end():])
    try:
        ours = position(fxc('/T', 'vs_5_0', '/E', 'main', '/O3', *(['/D', 'precise= '] if fault and 'unit' in os.path.basename(path) else []), text))
    finally:
        if text != path: os.remove(text)
    same = ours == position(fxc('/dumpbin', os.path.join(game_folder, '0x%s.vs_5_0.cso' % shader)))
    other += not same
    print('%s %s: SV_Position in %s' % ('ok  ' if same else 'FAIL', os.path.basename(path), 'the game\'s own sums' if same else 'OTHER sums than the game\'s'))
print('PASS' if other == 0 else 'FAIL (%d)' % other)
raise SystemExit(1 if other else 0)
