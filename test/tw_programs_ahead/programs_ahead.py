# Every ray tracing program (a kernel rt_d3d12.hpp embeds) that a request can be the first to ask for is made ahead, in
# RtScene12::Initialize's make_ahead. One that is missing there is compiled inside the request when the driver's cache does not
# hold it (a new driver, a new helper), and the game's picture stands still: 2.9 s for two of the reflections' (12-25).
# Reads the source alone. A program is
#   AHEAD    named in make_ahead;
#   START    used in Initialize alone, or in a function that Initialize always runs on a thread beside make_ahead (MakeSkyPrograms: a
#            root signature of its own, so make_ahead can not name its programs): no request waits for it;
#   WORKER   in a table of UnifiedKernel alone: a worker makes it (TakePipelines), the hybrid runs meanwhile; or in NEEAT_SIZED_KERNELS
#            (NeeatListSizeNow), Torch Lists at Low meanwhile;
#   LAB      used under the lab builds' defines alone;
#   REQUEST  anything else: red, but for ALLOWED.
# A build's twins (build.ps1 DxcHits: _neeat, DxcMaterials: _materials) have names in the generated tables alone. MakePso looks a new
# program's twin up there for a later request to ask for, so each table it asks, make_ahead has to ask too, for every build on its list,
# and main.cpp has to tell each scene whose add-on can bring materials so (ExpectHitMaterials).
# Then the test's own faults: each of FAULTS taken out of make_ahead's text, each of START_FAULTS and each of TWIN_FAULTS must be found.
# usage: python -I programs_ahead.py <repository> [--list]
import re
import sys
from pathlib import Path

LAB = ('UNIFIED_PT_CONTROL', 'RENODX_RECORDER', 'RENODX_PT_REUSE_TESTS', 'RENODX_REFERENCE', 'NRD_SAMPLER_ARMS', 'NRD_INPUT_HASH', 'RENODX_PATH_PROBE')
ALLOWED = {
    # RTX Remix makes NRD's at its first dispatch too (dxvk-remix a437ee8 rtx_nrd_context.cpp:252, :578).
    r'RT_NRD_(FRONT|FINISH)_\w+': "NRD's front and finish, made with its denoiser",
    r'RT_RRG_\w+': "AMD's Ray Regeneration: passes of their own root signature, made with AMD's context",
    r'RT_(DI_SHADE|NEEAT_FIRST_\w+)_PARTS': "a developer's switch (RENODX_TW_BORROWED_LIGHT) alone asks for them, and make_ahead makes them where it stands (PartsAhead)",
    r'RT_SHARC_VIEW': "the Debug View's pictures of the light cache alone ask for it",
    r'RT_\w+_ROWS': "a developer's row (Sky Light at Path End, Short Ray Light Fix)",
}
START_CALL = r'    const std::future<bool> \w+ = std::async\(std::launch::async, \[this\] \{ return (\w+)\(\); \}\);'
START_FAULTS = {  # the call's line put in this form
    "the sky's programs not made at the start": '',
    "the sky's programs made at the start in the recorder alone": '#if defined(RENODX_RECORDER)\n{}\n#endif',
    "the sky's programs made at the start under a condition": '    if (clusters_) {{\n  {}\n    }}',
}
FAULTS = ('RT_REFLECT_ONE_SHARC', 'RT_REFLECT_WHOLE', 'RT_REFLECT_ONE_WHOLE', 'RT_REFLECT_ONE_WHOLE_SHARC', 'RT_REFLECT_FILTER_WHOLE',
          'RT_SMOKE_LIGHT', 'RT_GI_FINAL_NRD', 'RT_FOG_MARCH', 'RT_FOG_CELLS_PICK', 'RT_FOG_CELLS_WALK', 'RT_FOG_CELLS_LAST', 'RT_FOG_CELLS_NEIGHBOURS', 'RT_SEEN_CLOTH')

MATERIALS_LOOP = r'      if \(hit_materials_expected_ && shader_model_6_6_\) \{\n.*?\n      \}\n'
TWIN_FAULTS = {  # the file, what stands there, what in its place
    "the materials' builds not on the list": ('rt_d3d12.hpp', r'made_ahead_\.push_back\(\{\.code = materials\}\);', ''),
    "the materials' builds on the list in the recorder alone": ('rt_d3d12.hpp', f'({MATERIALS_LOOP})', r'#if defined(RENODX_RECORDER)\n\1#endif\n'),
    "the materials' builds of a list not yet filled": ('rt_d3d12.hpp', f'(      const auto add_ahead = .*?)({MATERIALS_LOOP})', r'\2\1'),
    "the materials' builds under a condition of their own": ('rt_d3d12.hpp', r'if \(hit_materials_expected_ && shader_model_6_6_\)', 'if (hit_materials_expected_ && clusters_)'),
    "the NEE-AT twins not on the list": ('rt_d3d12.hpp', r'made_ahead_\.push_back\(\{\.code = twin\}\);', ''),
    "no scene told of the materials": ('main.cpp', r'made->ExpectHitMaterials\(\);', ''),
    "the scenes that leave the materials out told": ('main.cpp', r'\} else if \(material_data != nullptr\) \{', '} if (material_data != nullptr) {'),
}


def changed():
    print('FAIL: rt_d3d12.hpp no longer reads as this test expects')
    sys.exit(2)


def code_lines(text):
    """The lines without comments and texts, and each line's open #if conditions."""
    text = re.sub(r'"(?:[^"\\\n]|\\.)*"', lambda m: m.group(0) if m.group(0).endswith('.h"') else '""', text)
    lines, conditions, open_ones = [], [], []
    for line in text.split('\n'):
        line = re.sub(r'//.*', '', line)
        if m := re.match(r'\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)', line):
            word, rest = m.groups()
            if word in ('if', 'ifdef', 'ifndef'):
                open_ones.append('!(' + rest + ')' if word == 'ifndef' else rest)
            elif word == 'endif':
                open_ones.pop()
            else:
                open_ones[-1] = rest if word == 'elif' else '!(' + open_ones[-1] + ')'
        lines.append(line)
        conditions.append(tuple(open_ones))
    return lines, conditions


def in_lab(conditions):
    """Whether these conditions hold in a lab build alone."""
    return any(not condition.startswith('!(') and all(re.search(r'(?<!!)defined\s*\(\s*(' + '|'.join(LAB) + r')\b', part) for part in condition.split('||'))
               for condition in conditions)


def block(lines, start, end):
    """The first and last line of the block from the pattern `start` to the first line that is `end`."""
    first = next((i for i, line in enumerate(lines) if re.search(start, line)), None)
    last = next((i for i in range(first + 1, len(lines)) if lines[i].rstrip() == end), None) if first is not None else None
    if last is None:
        changed()
    return range(first, last + 1)


def programs(text):
    """name -> (kind, its lines)."""
    lines, conditions = code_lines(text)
    kernels = {m.group(1).upper() for line in lines if (m := re.match(r'\s*#include "(rt_\w+)\.h"', line))}
    initialize = block(lines, r'^  bool Initialize\(', '  }')
    ahead = block(lines, r'const auto make_ahead = \[&\] \{', '    };')
    workers = [range(i, next(end for end in range(i, len(lines)) if re.search(r'\}\)?;\s*$', lines[end])) + 1)
               for i, line in enumerate(lines) if ('UnifiedKernel' in line and re.search(r'\w_KERNELS = ', line)) or ' NEEAT_SIZED_KERNELS = ' in line]
    starts = [block(lines, rf'^  bool {call.group(1)}\(\) \{{', '  }') for i in initialize
              if (call := re.match(START_CALL, lines[i])) and conditions[i] == conditions[initialize[0]]]
    uses = {}
    for i, line in enumerate(lines):
        if '#include' not in line:
            for name in re.findall(r'(?<!:)\bRT_[A-Z0-9_]+\b', line):  # not dlaa_bridge::RT_PATH_SER, a request's bit
                name = name.removesuffix('_NEEAT')  # rt_neeat_twins.h's: add_ahead makes a build's twin with it
                if name in kernels:
                    uses.setdefault(name, []).append(i)
    found = {}
    for name, places in sorted(uses.items()):
        rest = [i for i in places if not in_lab(conditions[i])]
        if any(i in ahead for i in rest):
            found[name] = ('AHEAD', places)
        elif not rest:
            found[name] = ('LAB', places)
        elif all(i in initialize or any(i in start for start in starts) for i in rest):
            found[name] = ('START', rest)
        elif all(i in initialize or any(i in worker for worker in workers) for i in rest):
            found[name] = ('WORKER', rest)
        else:
            found[name] = ('REQUEST', [i for i in rest if i not in initialize])
    if sum(kind == 'AHEAD' for kind, _ in found.values()) < 80:
        changed()
    return found


def missing(found):
    return {name: places for name, (kind, places) in found.items()
            if kind == 'REQUEST' and not any(re.fullmatch(pattern, name.removesuffix('_OMM')) for pattern in ALLOWED)}


def twins_missing(text, main_text):
    """What is wrong with the twins' way onto the list."""
    lines, conditions = code_lines(text)
    ahead = block(lines, r'const auto make_ahead = \[&\] \{', '    };')
    adding = block(lines[:ahead[-1]], r'const auto add_ahead = \[&\]', '      };')
    calls = [i for i in ahead if re.search(r'^ +add_(query_)?ahead\(', lines[i])]
    making = next((i for i in ahead if 'OnCompilerThreads(made_ahead_.size()' in lines[i]), None)
    asked = {m.group(1): i for i in block(lines, r'^  bool MakePso\(', '  }') if (m := re.search(r'TwinOf\((\w+_TWINS), code\)', lines[i])) and not in_lab(conditions[i])}
    if not {'NEEAT_TWINS', 'MATERIAL_TWINS'} <= asked.keys() or making is None or not calls:
        changed()
    bad = []
    for table, first in asked.items():
        # In add_ahead for every build that is named; or behind the last of them, for the NEE-AT twins too.
        after = range(calls[-1] + 1, making)
        if not any((m := re.search(rf'if \(const auto (\w+) = TwinOf\({table}, ', lines[i]))
                   and f'made_ahead_.push_back({{.code = {m.group(1)}}});' in lines[i + 1] and set(conditions[i]) <= set(conditions[first])
                   for i in ((*adding, *after) if table == 'NEEAT_TWINS' else after)):
            bad.append(f'a request asks for the twins of {table} first (MakePso, line {first + 1}), make_ahead does not make them')
    # A condition of the materials' that is false on a PC whose requests bring them would leave them to the request.
    if [line.strip() for i in ahead if 'hit_materials_expected_' in (line := lines[i])] != ['if (hit_materials_expected_ && shader_model_6_6_) {']:
        bad.append("the materials' builds: another condition than what OpenHitMaterials itself asks for")
    if not re.search(r'if \(hit_materials_left_out\) \{\s*made->LeaveOutHitMaterials\(\);\s*\} else if \(material_data != nullptr\) \{\s*made->ExpectHitMaterials\(\);\s*\}\s*return made;',
                     '\n'.join(code_lines(main_text)[0])):
        bad.append("main.cpp's new_scene does not tell a scene that materials can come (ExpectHitMaterials)")
    return bad


def main():
    helper = Path(sys.argv[1]) / 'src/games/twattila/dlaa_helper'
    text = (helper / 'rt_d3d12.hpp').read_text(encoding='utf-8')
    main_text = (helper / 'main.cpp').read_text(encoding='utf-8')
    found = programs(text)
    if '--list' in sys.argv:
        for name, (kind, places) in found.items():
            print(f'{kind:8} {name} {" ".join(str(i + 1) for i in places[:6])}')
    kinds = [kind for kind, _ in found.values()]
    print(', '.join(f'{kind} {kinds.count(kind)}' for kind in sorted(set(kinds))))
    red = missing(found)
    for name, places in red.items():
        print(f'BAD {name}: a request asks for it first (line {places[0] + 1}), make_ahead does not name it')
    twins = twins_missing(text, main_text)
    for line in twins:
        print('BAD', line)
    unseen = []
    for fault in FAULTS:
        without, count = re.subn(rf'^ +add_(query_)?ahead\({fault}\b.*\n', '', text, flags=re.M)
        if fault not in red and (count != 1 or fault not in missing(programs(without))):
            unseen.append(fault)
            print(f'BAD the fault "{fault} taken out" is not found')
    for fault, form in START_FAULTS.items():
        planted, count = re.subn(f'^{START_CALL}$', lambda call: form.format(call.group(0)), text, flags=re.M)
        if count != 1 or not {'RT_ENV_FIT', 'RT_ENV_PICTURE_FIT'} <= missing(programs(planted)).keys():
            unseen.append(fault)
            print(f'BAD the fault "{fault}" is not found')
    for fault, (file, old, new) in TWIN_FAULTS.items():
        planted, count = re.subn(old, new, main_text if file == 'main.cpp' else text, flags=re.S)
        if count != 1 or not (twins_missing(text, planted) if file == 'main.cpp' else twins_missing(planted, main_text)):
            unseen.append(fault)
            print(f'BAD the fault "{fault}" is not found')
    red_count = len(red) + len(twins)
    print(f'FAIL: {red_count} programs or tables, {len(unseen)} faults not found' if red_count or unseen
          else f'PASS, {len(FAULTS) + len(START_FAULTS) + len(TWIN_FAULTS)} faults found')
    return 1 if red_count or unseen else 0


sys.exit(main())
