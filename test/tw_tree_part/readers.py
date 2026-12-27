# Which tests may stand on the tree's one precompiled part (test\tw_precompiled.ps1, Get-TreePart): everything rt_core.hpp includes is read before a program's first
# line, as the tree has it. So a test goes without the part when
#   - a file of its folder that is no C++ names a header of the part: its fault or its older form changes that header (not when every call of Get-TreePart has
#     -Changed: that asks by itself);
#   - it copies header folders: a program over the part finds a header twice;
#   - its C++, or a header of ours that it reads and the part does not hold, sets or takes away a word that a header of the part asks for.
# The includes are followed as clang does (the includer's folder, then the -I folders), those under an #if too: rather one test too many without.
#   python -I -X utf8 readers.py [--include <build\...include>]    every test that reads rt_core.hpp, one line each; exit 1 when one that asks for the part may not
import collections, pathlib, re, sys

R = pathlib.Path(__file__).resolve().parents[2]
GAME = R / 'src/games/twattila'
include = pathlib.Path(sys.argv[sys.argv.index('--include') + 1]) if '--include' in sys.argv else R / 'build/twattila.include'
DIRS = [R, include, R / 'external/reshade', R / 'external/frozen/include', R / 'external/Detours/include', R / 'external/gtl/include', GAME]
texts, found = {}, {}


def text(path):
    if path not in texts:
        lines, stack = [], []  # of each #if around the line: does C++ read it (a header that shaders read too)?
        for line in re.sub(r'/\*.*?\*/|//[^\n]*', '', path.read_text(encoding='utf-8', errors='replace'), flags=re.S).split('\n'):
            if mark := re.match(r'\s*#\s*(if\w*|el\w+|endif)\b(.*)', line):
                asked = '__cplusplus' in mark[2]
                if mark[1].startswith('if'):
                    stack.append([not asked or (mark[1] != 'ifndef' and '!' not in mark[2]), asked])
                elif mark[1] == 'endif' and stack:
                    stack.pop()
                elif stack and stack[-1][1]:
                    stack[-1][0] = not stack[-1][0]
            if all(read for read, _ in stack):
                lines.append(line)
        texts[path] = '\n'.join(lines)
    return texts[path]


def find(by, name, quoted):
    for folder in ([by.parent] if quoted else []) + DIRS:
        key = (folder, name)
        if key not in found:
            found[key] = (folder / name).resolve() if (folder / name).is_file() else None
        if found[key]:
            return found[key]


def closure(start, skip=()):
    seen, todo = set(), list(start)
    while todo:
        path = todo.pop()
        if path in seen or path in skip:
            continue
        seen.add(path)
        if path.is_relative_to(include.resolve()):
            continue  # a shader's numbers
        for mark, name in re.findall(r'^[ \t]*#[ \t]*include[ \t]*([<"])([^>"\n]+)[>"]', text(path), re.M):
            to = find(path, name, mark == '"')
            if to:
                todo.append(to)
    return seen


core = (GAME / 'rt_core.hpp').resolve()
part = closure([core]) - {core}
shaders = (include / 'embed/shaders.h').resolve()
if shaders.is_file():
    part |= {(shaders.parent / name).resolve() for name in re.findall(r'"([^"]+)"', shaders.read_text(encoding='utf-8', errors='replace'))}
leaves = {path.name.lower() for path in part}
words = set()
for path in part:
    if not path.is_relative_to(include.resolve()):
        words.update(re.findall(r'[A-Za-z_]\w*', text(path)))
DEFINE = re.compile(r'^[ \t]*#[ \t]*(?:define|undef)[ \t]+(\w+)', re.M)
own = {word for path in part if not path.is_relative_to(include.resolve()) for word in DEFINE.findall(text(path))}  # the part's own macros: a source that sets one again is asked too

red, count = 0, collections.Counter()
for run in sorted((R / 'test').glob('tw_*/run.ps1')):
    sources = [path.resolve() for path in run.parent.rglob('*') if path.suffix in ('.cpp', '.hpp', '.h')]
    reads = closure(path for path in sources if path.suffix == '.cpp')
    if core not in reads:
        continue
    why = []
    asks = re.sub(r'(?m)^\s*#.*$', '', run.read_text(encoding='utf-8', errors='replace'))
    calls = re.findall(r'Get-TreePart\b.*', asks)
    for path in sorted(run.parent.rglob('*')):
        if path.is_file() and path.suffix in ('.ps1', '.py', '.txt', '.tsv', '.json', '.diff', '.patch'):
            said = path.read_text(encoding='utf-8', errors='replace')
            said = re.sub(r'(?m)^\s*#.*$|\s#\s.*$', '', said) if path.suffix in ('.ps1', '.py') else said
            if not calls or not all('-Changed' in call for call in calls):
                why += [f'{path.name} names {name}' for name in sorted({name.lower() for name in re.findall(r'[\w.]+\.(?:hpp|h)\b', said)} & leaves)]
            if re.search(r"robocopy|copytree|Copy-Item.*(?:-Recurse|\*\.h(?:pp|\*)?['\"\s,)])", said):
                why.append(f'{path.name} copies header folders')
    for path in sorted((reads | set(sources)) - part - {core}):
        if not path.is_relative_to(include.resolve()):  # what stands behind a source's last #include reaches no header
            before = text(path)[:text(path).rfind('#include')] if path.suffix == '.cpp' else text(path)
            why += [f'{path.name} sets {word}' for word in sorted(set(DEFINE.findall(before)) & words)]
    kind = 'RED: asks and may not' if calls and why else 'over the part' if calls else 'over a part of its own' if 'New-PrecompiledPart' in asks else 'goes without' if why else 'may, does not ask'
    red += kind.startswith('RED')
    count[kind] += 1
    print(f"{run.parent.name[3:]:26} {kind}{': ' if why else ''}{'; '.join(why[:6])}{' ...' if len(why) > 6 else ''}")
print(f'{len(part)} files in the part ({len(leaves)} names); ' + ', '.join(f'{n} {kind}' for kind, n in count.items()))
if not part or core in part or shaders not in part:
    sys.exit('FAIL the part was not followed (no shaders.h: give --include)')
print('FAIL' if red else 'PASS', 'readers')
sys.exit(1 if red else 0)
