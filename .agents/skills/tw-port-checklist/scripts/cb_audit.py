"""Replaced game shaders against the game's originals: python -I cb_audit.py [game ...] [--embed <our .cso folder>] [--tree <repo>]
                                                                    [--dump <folder of more originals> ...]
(default twattila in the checkout this script is in; Tales of Arise and Expeditions: Rome read their runtime dumps, see DUMPS;
--dump: packs the game's dump lacks, Rome II's blood_rome2.pack, Warhammer III's shaders.pack).
SM4 / SM5 only: R.U.S.E.'s D3D9 shaders have no cbuffers to compare.
1. Which constant buffer components the original reads that our build no longer reads, and which it reads that the original does
   not (the decompiler's mix-ups show up as one of each). Names from the original's reflection. Buffers the original does not
   declare at all are our own (cb13 the settings, cb12 the render share, cb9 the lights...): named after "ours:", no difference
   by themselves.
2. Instructions: which constants each instruction of the original reads, component by destination component, and whether our
   build has that instruction (a mix-up hidden by another path of the same shader reading the same constant shows only here).
3. dp2 x, c.cccc, c.cccc = 2 c^2: the decompiler writes dot(c, c) on a scalar, which compiles to c * c.
Part 2 also lists what we changed on purpose: read each line against the source.
Last lines: the counts; the shaders that both lose and gain a constant of the game's (the mix-up's mark: read these first); what was not compared (no original in the dump, no build), .cso files older than their source, and shaders
with a hash in another name form, which nothing here reads. Exit 1 if a shader was not compared, 2 without a build."""
import collections
import ctypes
import pathlib
import re
import sys

compiler = ctypes.WinDLL('d3dcompiler_47.dll')


def disassemble(path):
    data = pathlib.Path(path).read_bytes()
    blob = ctypes.c_void_p()
    result = compiler.D3DDisassemble(data, len(data), 0, None, ctypes.byref(blob))
    assert result == 0, hex(result & 0xFFFFFFFF)
    vtable = ctypes.cast(ctypes.cast(blob, ctypes.POINTER(ctypes.c_void_p))[0], ctypes.POINTER(ctypes.c_void_p))
    get_pointer = ctypes.WINFUNCTYPE(ctypes.c_void_p, ctypes.c_void_p)(vtable[3])
    get_size = ctypes.WINFUNCTYPE(ctypes.c_size_t, ctypes.c_void_p)(vtable[4])
    return ctypes.string_at(get_pointer(blob), get_size(blob)).decode('ascii', 'replace')


def code(text):
    body = text[text.index('\ndcl_') if '\ndcl_' in text else 0:]
    return [line.strip() for line in body.splitlines() if line.strip() and not line.startswith(('dcl_', '//'))]


def reads(text):
    """(cb, register, component) read by the code; only components the instruction really uses is hard, so the whole swizzle."""
    used = collections.Counter()
    for line in code(text):
        for buffer, register, swizzle in re.findall(r'cb(\d+)\[(\d+)\]\.?([xyzw]*)', line):
            for component in set(swizzle or 'xyzw'):
                used[(int(buffer), int(register), component)] += 1
    return used


def declared(text):
    """The constant buffer slots the shader declares."""
    return {int(slot) for slot in re.findall(r'^\s*dcl_constantbuffer [Cc][Bb](\d+)\[', text, re.M)}


def names(text):
    """cbN[r].c -> name, from the header's reflection."""
    binds = {name: int(slot) for name, slot in re.findall(r'^// (\S+)\s+cbuffer\s+NA\s+NA\s+cb(\d+)', text, re.M)}
    table = {}
    current = None
    for line in text.splitlines():
        m = re.match(r'// cbuffer (\S+)', line)
        if m:
            current = m[1]
            continue
        m = re.match(r'//\s+(.+?)\s+(\w+)(\[\d+\])?;\s+// Offset:\s+(\d+) Size:\s+(\d+)', line)
        if m and current in binds:
            offset, size = int(m[4]), int(m[5])
            for byte in range(offset, offset + size, 4):
                table[(binds[current], byte // 16, 'xyzw'[(byte % 16) // 4])] = f'{m[2]}+{byte - offset}'
    return table


OPERAND = re.compile(r'(-?)(\|?)cb(\d+)\[(\d+)\]\.([xyzw]{1,4})\|?')


def per_component(text):
    """Instructions reading two different components of a constant, as (opcode, sign, cb, register, components for the
    destination's mask in order), plus each operand pair's order is dropped: fxc swaps commutative operands."""
    found = collections.Counter()
    for line in code(text):
        parts = line.split(None, 1)
        if len(parts) < 2:
            continue
        opcode = parts[0].split('_')[0]
        dest = re.match(r'[ro]\d+\.([xyzw]+),', parts[1])
        if not dest:
            continue
        mask = dest[1]
        for sign, bars, buffer, register, swizzle in OPERAND.findall(parts[1]):
            if len(swizzle) == 1:
                continue
            used = tuple(swizzle['xyzw'.index(c)] for c in mask)
            if len(set(used)) > 1:
                found[(opcode, sign + bars, int(buffer), int(register), ''.join(used))] += 1
    return found


def same_dots(text):
    """dp2 x, c.cccc, c.cccc: (cb, register, component)."""
    return [(int(m[1]), int(m[2]), m[3]) for m in re.finditer(r'dp2\S* \S+, cb(\d+)\[(\d+)\]\.([xyzw])\3{3}, cb\1\[\2\]\.\3{4}', '\n'.join(code(text)))]


arguments = sys.argv[1:]
if '--help' in arguments:
    raise SystemExit(__doc__)
ROOT = pathlib.Path(__file__).resolve().parents[4]
if '--tree' in arguments:
    at = arguments.index('--tree')
    ROOT = pathlib.Path(arguments[at + 1]).resolve()
    del arguments[at:at + 2]
DECOMPILER = ROOT / 'bin/cmd_Decompiler-1.3.16'
# Dumps outside the TW packs' dump_shader_<game>_pack/cso form (runtime dumps: 0x<CRC>.<target>.cso, several folders;
# Ryse's: 3Dmigoto's runtime dump, its csos at the top).
DUMPS = {
    'twshogun2completeedition': ['dump_shader_shogun2_pack/cso'],
    'talesofarise': ['dump_shaders_tales_of_arise', 'dump_shaders_tales_of_arise/New_1'],
    'expeditionsrome': ['dump_shaders_Expeditions_rome/all_shaders_', 'dump_shaders_Expeditions_rome'],
    'rysesonofrome': ['dump_shader_ryse'],
}
# --embed <folder>: our compiled shaders from elsewhere (one game), instead of the newest build / build32 embed.
embed_override = None
if '--embed' in arguments:
    at = arguments.index('--embed')
    embed_override = pathlib.Path(arguments[at + 1])
    del arguments[at:at + 2]
more_dumps = []
while '--dump' in arguments:
    at = arguments.index('--dump')
    more_dumps.append(pathlib.Path(arguments[at + 1]))
    del arguments[at:at + 2]
not_compared = 0
for game in arguments or ['twattila']:
    dumps = [DECOMPILER / folder for folder in DUMPS.get(game, [f'dump_shader_{game}_pack/cso'])] + more_dumps
    embeds = [root / f'{game}.include/embed' for root in (ROOT / 'build32', ROOT / 'build')]
    newest = sorted((e for e in embeds if e.exists()), key=lambda e: max((p.stat().st_mtime for p in e.glob('*.cso')), default=0))
    if embed_override is None and not newest:
        print(f'{game}: no build ({" or ".join(str(e) for e in embeds)}): build the add-on first, or give --embed')
        sys.exit(2)
    embed = embed_override or newest[-1]
    folder = ROOT / 'src/games' / game
    shaders = sorted(folder.glob('shaders/*_0x*.hlsl'))
    print('=====', game, embed)
    clean = only_ours = 0
    missing, old, swapped = [], [], []
    # Generated motion / RT capture shaders: their first line names the game's shader.
    for source in sorted(folder.glob('*.hlsl')):
        with source.open(errors='replace') as file:
            if re.search(r"the game's 0x[0-9A-Fa-f]{8}", file.readline()):
                shaders.append(source)
    for source in shaders:
        crc_in_name = re.search(r'_(0x[0-9A-Fa-f]{8})\.', source.name)
        crc = crc_in_name[1] if crc_in_name else re.search(r"the game's (0x[0-9A-Fa-f]{8})", source.read_text(errors='replace'))[1]
        originals = [path for dump in dumps for path in dump.glob(f'{crc}.*.cso')]
        built = embed / f'{crc if crc_in_name else source.name.split(".")[0]}.cso'
        if not originals or not built.exists():
            missing.append(source.name + (' no original' if not originals else ' no build'))
            continue
        if embed_override is None and built.stat().st_mtime < source.stat().st_mtime:
            old.append(source.name)
        original = disassemble(originals[0])
        ours = disassemble(built)
        table = names(original)
        table_ours = names(ours)
        before, after = reads(original), reads(ours)
        lost = sorted(key for key in before if key not in after)
        lost_names = sorted({table.get(key, f'cb{key[0]}[{key[1]}].{key[2]}') for key in lost})
        ours_slots = declared(ours) - declared(original)
        added = sorted(key for key in after if key not in before and key[0] not in ours_slots)
        added_names = sorted({table_ours.get(key, table.get(key, f'cb{key[0]}[{key[1]}].{key[2]}')) for key in added})
        lost_shapes = sorted((per_component(original) - per_component(ours)).keys())
        lost_dots = [d for d in same_dots(original) if d not in same_dots(ours)]
        if lost or added or lost_shapes or lost_dots:
            print(source.name)
            if lost and added:
                swapped.append(source.name)
            if lost or added:
                print(f'   lost:  {lost_names}\n   added: {added_names}' + (f'\n   ours:  {" ".join(f"cb{slot}" for slot in sorted(ours_slots))}' if ours_slots else ''))
            for shape in lost_shapes:
                print('   instruction:', shape[0], f'{shape[1]}cb{shape[2]}[{shape[3]}]', shape[4], [table.get((shape[2], shape[3], c), '?').split('+')[0] for c in shape[4]])
            for dot in lost_dots:
                print('   dp2 c c lost:', dot, table.get(dot))
        else:
            clean += 1
            only_ours += bool(ours_slots)
    print('same:', clean, 'of', len(shaders), f'({only_ours} of them read our own buffers too)', '| not compared:', missing)
    if swapped:
        print(f'{len(swapped)} lose and gain a constant of the game\'s, read first: {swapped}')
    if old:
        print(f'{len(old)} .cso older than their source, build first: {old}')
    unread = sorted(path.relative_to(folder).as_posix() for path in folder.rglob('*0x*.hlsl') if path not in shaders)
    if unread:
        print(f'{len(unread)} with a hash in another name form, not read here: {unread}')
    not_compared += len(missing)
sys.exit(1 if not_compared else 0)
