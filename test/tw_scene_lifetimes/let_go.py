"""Does every place in the helper's source that lets go of a thing a scene points at hand it to HoldByScene?

A log (README.md) shows only the places a run reached. This reads the source instead: a line that gives a bottom or top level, a
cluster buffer or a micromap array to releases_, or overwrites, resets or erases one with no hold in the lines beside it, is
named. It knows the members by their names: a new member that holds such a thing goes into THING, a new function that lets one go
into HOLDERS.
  python -I let_go.py <rt_d3d12.hpp>    0: every place holds; 1: the others are named
"""
import pathlib
import re
import sys

# With and without the last _: the helper's own members, and SceneSet's. Not made-> (a room on its way in, in no scene yet) nor a declaration.
TOP = r'(?<!made->)(?<!> )\b(?:blas(?:\[\w+\])?|tlas_?|clas_?|cluster_blases_?(?:\[\w+\])?)'
THING = rf'(?:{TOP}|\b(?:micromaps|micromap_inputs|own))'
HOLD = r'\bHoldByScene\('
MESH = r'\b(?:HoldByScene|ReleaseBlas|ReleaseMesh)\('
# What takes a thing away; the call that has to stand beside it (none: always wrong); how many lines before and after it.
TAKES = [(re.compile(takes), hold and re.compile(hold), before, after) for takes, hold, before, after in (
    (rf'(?:releases_\.push_back\(|^\s*\.\w+ = ).*std::move\([^()]*{THING}\)', None, 0, 0),
    (rf'{THING}(?:\.Reset\(\)| = nullptr| = \{{\}})', None, 0, 0),
    (r'\bmicromaps = std::exchange\(', r'\bReleaseBlas\(&\w+(?:\.|->)micromaps, 0, "micromaps"\)', 4, 0),
    (r'\bmicromap_inputs = std::move\(', r'\b(?:HoldByScene|ReleaseMesh)\(', 10, 0),
    # A place gives nothing back by itself, and a moved one stays full: it is exchanged, or taken for the way back (TakePlace).
    # A far tree's array is a buffer that was in no place yet.
    (r'(?<!\* )(?<!uint32_t )(?<!VIRTUAL_ADDRESS )\bmicromaps = (?!std::exchange\(|\{\.own = card\.micromaps,)|std::move\([^()]*\b(?:micromaps|array)\)', None, 0, 0),
    (r'\bmicromaps_baked_\.push_back\(std::move\(made\.bake\)\)', r'releases_\.push_back\(TakePlace\(&made\.array\)\)', 2, 0),
    (r'made\.bake->positions\)\}', r'releases_\.push_back\(TakePlace\(&made\.array\)\)', 2, 0),
    (rf'{TOP} = (?:std::move|Buffer)\(', MESH, 10, 0),
    (r'\bmesh = \{\.blas = ', MESH, 10, 0),
    (rf'for \(auto\* \w+ : \{{std::addressof\([^()]*{THING}\)', HOLD, 0, 1),
    (r'\b(?:idle|second|scene_sets_\[\w+\]) = \{\};', HOLD, 3, 0),
    (r'\b(?:second|scene_sets_\[\w+\])\.heaps(?:\.(?:clear|erase|resize|pop_back)\(| = )', None, 0, 0),
    (r'\bmeshes_\.(?:erase|clear)\(', r'\bReleaseMesh\(', 4, 0),
    (r'\bsets_\.(?:erase|clear)\(', r'\bfree_set\(', 4, 0),
    (r'\berase_if\(meshes_,', r'\bReleaseMesh\(', 0, 10),
    (r'\berase_if\(sets_,', r'\bfree_set\(', 0, 7),
)]
# Micromap arrays no list built: in no scene.
NEVER_BUILT = re.compile(r'^set->micromap(?:s|_inputs)\.Reset\(\);$')
# build_sun_alone's `*blas`, inside it alone: the smoke's (its cards and their boxes) and the sun cards' structures. They go by request
# number, for they stand only in the smoke's top level (smoke_desc), which no kept scene has: put into the scene itself, one is wrong.
SUN_ALONE_BODY = 'const auto build_sun_alone = '
SUN_ALONE = re.compile(r'\*blas\b')
SUN_ALONE_THINGS = r'(?:sun_cards|smoke|smoke_boxes)_blas_'
SUN_ALONE_WRONG = re.compile(rf'\bbuild_sun_alone\((?!std::addressof\({SUN_ALONE_THINGS}\))|\bAddInstance\((?!slot, &smoke_desc, ).*\b{SUN_ALONE_THINGS}->')
# The second set on its way, `set` alone: made on a worker, or thrown away before any trace built into it. In no scene.
UNUSED_BODIES = (('last_scene_making_ = std::async(', '      });'), ('void ThrowLastSceneAway(', '  }'))
UNUSED = re.compile(r'^(?:releases_\.push_back\(.*std::move\(set\.\w+\)|set\.tlas = Buffer\()')
# The functions that let things go for others, or a room as a whole: what each has to call.
HOLDERS = {
    'void UsePlacedRoom(': ('HoldByScene("top"',),
    'bool UseClusterRoom(': ('HoldByScene("clusters"',),
    'void ReleaseMesh(': ('ReleaseBlas(&mesh->blas', 'ReleaseBlas(&mesh->micromaps, frame, "micromaps")'),
    'void ReleaseBlas(': ('HoldByScene(kind',),
    'void GiveLastSceneBack(': ('HoldByScene("top"', 'HoldByScene("clusters", {.resource', 'HoldByScene("clusters", {.heaps', 'HoldByScene("units"'),
}

# Close lets last frame's scene go itself, with the card done and said so: these lines of its body, in this order.
CLOSE = ('  void Close() {', 'WaitForGpuBeforeRelease(', 'std::format("close {} {}"', 'last_scene_coming_ = last_scene_making_.get();', 'GiveLastSceneBack();', 'scene_turn_ = 0;',
         'std::erase_if(held_by_scene_,', 'std::erase_if(releases_, [](const Release& release) { return release.last_scene; });', 'ForgetLastScene();')


def main() -> int:
    lines = pathlib.Path(sys.argv[1]).read_text(encoding='utf-8').splitlines()
    code = [line.split('//')[0] for line in lines]
    seen = 0
    wrong = []
    alone = next((at for at, line in enumerate(code) if SUN_ALONE_BODY in line), len(code))
    alone_end = next((at for at in range(alone, len(code)) if code[at].startswith('      };')), alone)
    unused = set()
    for start_text, end_text in UNUSED_BODIES:
        start = next((at for at, line in enumerate(code) if start_text in line), len(code))
        end = next((at for at in range(start, len(code)) if code[at].startswith(end_text)), start)
        unused |= {at for at in range(start, end) if UNUSED.match(code[at].strip())}
    for at, line in enumerate(code):
        if at in unused:
            continue
        for takes, hold, before, after in TAKES:
            if not takes.search(line) or NEVER_BUILT.match(line.strip()) or (alone < at < alone_end and SUN_ALONE.search(line)):
                continue
            seen += 1
            if hold is None or not any(hold.search(near) for near in code[max(at - before, 0):at + after + 1]):
                wrong.append(f'{at + 1}: {lines[at].strip()}')
            break
    wrong += [f'{at + 1}: {lines[at].strip()}' for at, line in enumerate(code) if SUN_ALONE_WRONG.search(line)]
    for holder, calls in HOLDERS.items():
        start = next((at for at, line in enumerate(code) if holder in line), None)
        if start is None:
            wrong.append(f'{holder} not found')
            continue
        end = next(at for at in range(start, len(code)) if code[at].startswith('  }'))
        for call in calls:
            seen += 1
            if not any(call in line for line in code[start + 1:end]):
                wrong.append(f'{start + 1}: {holder} without {call}')
    text = '\n'.join(code)
    start = text.find(CLOSE[0])
    places = [text.find(line, max(start, 0), text.find('\n  }', start)) for line in CLOSE]
    seen += 1
    if -1 in places or places != sorted(places):
        wrong.append(f'Close: {[line for line, place in zip(CLOSE, places) if place == -1] or "order"}')
    print(f"{'FAIL' if wrong else 'PASS'} let_go: {seen} places, {len(wrong)} without a hold", *wrong, sep='\n  ')
    return 1 if wrong else 0


sys.exit(main())
