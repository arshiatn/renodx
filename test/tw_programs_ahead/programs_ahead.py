# Every ray tracing program (a kernel rt_d3d12.hpp embeds) that a request can be the first to ask for is made ahead, in
# RtScene12::Initialize's make_ahead. One that is missing there is compiled inside the request when the driver's cache does not
# hold it (a new driver, a new helper), and the game's picture stands still: 2.9 s for two of the reflections' (12-25).
# Reads the source alone. A program is
#   AHEAD    named in make_ahead;
#   START    used in Initialize alone, or in a function that Initialize always runs on a thread beside make_ahead (MakeSkyPrograms: a
#            root signature of its own, so make_ahead can not name its programs): no request waits for it;
#   WORKER   in a table of UnifiedKernel alone: a worker makes it (TakePipelines), the hybrid runs meanwhile;
#   LAB      used under the lab builds' defines alone;
#   UNASKED  named in make_ahead alone (or beside it under the lab builds' defines): red, the player pays its making and its memory for nothing;
#   REQUEST  anything else: red, but for ALLOWED.
# And no request makes one past MakePso: only MakePso takes what was made ahead and says so where it was not ("A program was made
# inside a request", what tw_late_sun case=ahead reads).
# Then the test's own faults: each of FAULTS taken out of make_ahead's text and each of START_FAULTS must be found.
# usage: python -I programs_ahead.py <repository> [--list]
import re
import sys
from pathlib import Path

LAB = ('UNIFIED_PT_CONTROL', 'RENODX_RECORDER', 'RENODX_PT_REUSE_TESTS', 'RENODX_REFERENCE', 'NRD_SAMPLER_ARMS', 'NRD_INPUT_HASH', 'RENODX_PATH_PROBE')
ALLOWED = {
    r'RT_NRD_FINISH_(SUN|AMBIENT)': 'a test switch (RENODX_TW_TEST_NRD_OLD_FINISH)',
    r'RT_RRG_\w+': "AMD's Ray Regeneration: made on its library's thread (RrgLibrary::MakePrograms), NRD draws until they are ready",
    r'RT_\w+_ROWS': "a developer's row (Sky Light at Path End, Short Ray Light Fix)",
}
START_CALL = r'    const std::future<bool> \w+ = std::async\(std::launch::async, \[this\] \{ return (\w+)\(\); \}\);'
START_FAULTS = {  # the call's line put in this form
    "the sky's programs not made at the start": '',
    "the sky's programs made at the start in the recorder alone": '#if defined(RENODX_RECORDER)\n{}\n#endif',
    "the sky's programs made at the start under a condition": '    if (clusters_) {{\n  {}\n    }}',
}
FAULTS = ('RT_REFLECT_RESERVOIR_SHARC', 'RT_REFLECT_ONE_SHARC', 'RT_REFLECT_WHOLE', 'RT_REFLECT_ONE_WHOLE', 'RT_REFLECT_ONE_WHOLE_SHARC', 'RT_REFLECT_FILTER_WHOLE',
          'RT_SMOKE_LIGHT', 'RT_GI_FINAL_NRD', 'RT_FOG_MARCH', 'RT_FOG_CELLS_PICK', 'RT_FOG_CELLS_WALK', 'RT_FOG_CELLS_LAST', 'RT_FOG_CELLS_NEIGHBOURS',
          'RT_NRD_FRONT_REFLECT', 'RT_NRD_FRONT_PAIR')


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
    balanced = block(lines, r'^  static .* BalancedTwins\(\) \{', '  }') if any('BalancedTwins()' in lines[i] for i in ahead) else ()
    workers = [range(i, next(end for end in range(i, len(lines)) if re.search(r'\}\)?;\s*$', lines[end])) + 1)
               for i, line in enumerate(lines) if 'UnifiedKernel' in line and re.search(r'\w_KERNELS = ', line)]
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
        if any(i in ahead or i in balanced for i in rest):
            found[name] = ('AHEAD' if any(i not in ahead for i in rest) else 'UNASKED', places)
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


def denoisers_missing(text):
    """NRD's denoisers that EnsureNrd is asked for, each with its finishing pass (nrd_programs_'s key), and make_ahead does not name so; and those
    it names that nobody asks for."""
    lines, conditions = code_lines(text)
    ahead = block(lines, r'const auto make_ahead = \[&\] \{', '    };')
    named = {pair for i in ahead if not in_lab(conditions[i]) for pair in re.findall(r'\{nrd::Denoiser::(\w+), (RT_NRD_FINISH_\w+)\}', lines[i])}
    code = '\n'.join(lines)
    asked = set()
    for call in re.finditer(r'\bEnsureNrd\((?:(?!\bEnsureNrd\()[^;])*', code):
        denoiser = re.search(r'nrd::Denoiser::(\w+)', call.group(0))
        if denoiser is None:
            continue  # its own head
        finish = re.search(r'\bRT_NRD_FINISH_\w+', call.group(0))
        if finish is None:  # by a local: what it holds without a test switch stands first
            local = re.search(r'\b(?:\w+_)?finish\b', call.group(0))
            held = re.findall(rf'D3D12_SHADER_BYTECODE {local.group(0)} = .*?(\bRT_NRD_FINISH_\w+)', code[:call.start()], re.S) if local else []
            if not held:
                changed()
            asked.add((denoiser.group(1), held[-1]))
        else:
            asked.add((denoiser.group(1), finish.group(0)))
    if len(asked) < 7:
        changed()
    return sorted(asked - named), sorted(named - asked)


def past_make_pso(text):
    """The lines that make a pipeline in the player's helper outside MakePso, Initialize, the functions Initialize alone calls and those it starts
    on a thread of their own (START_CALL; a request calls one again only where the start could not)."""
    lines, conditions = code_lines(text)
    initialize = block(lines, r'^  bool Initialize\(', '  }')
    started = {call.group(1) for i in initialize if (call := re.match(START_CALL, lines[i]))}
    bad = []
    for i, line in enumerate(lines):
        if not re.search(r'->Create(ComputePipelineState|PipelineState|StateObject)\(', line) or in_lab(conditions[i]) or i in initialize:
            continue
        head = next(re.match(r'  \w[^(]*\b(\w+)\(', lines[at]) for at in range(i, -1, -1) if re.match(r'  \w[^(]*\(.*', lines[at]))
        calls = [at for at, other in enumerate(lines) if re.search(rf'\b{head.group(1)}\(', other) and not re.match(rf'  \w[^(=]*\b{head.group(1)}\(.*\{{$', other)]
        if head.group(1) not in {'MakePso', *started} and not (calls and all(at in initialize for at in calls)):
            bad.append((head.group(1), i))
    return bad


def main():
    text = (Path(sys.argv[1]) / 'src/games/twattila/dlaa_helper/rt_d3d12.hpp').read_text(encoding='utf-8')
    found = programs(text)
    if '--list' in sys.argv:
        for name, (kind, places) in found.items():
            print(f'{kind:8} {name} {" ".join(str(i + 1) for i in places[:6])}')
    kinds = [kind for kind, _ in found.values()]
    print(', '.join(f'{kind} {kinds.count(kind)}' for kind in sorted(set(kinds))))
    red = missing(found)
    for name, places in red.items():
        print(f'BAD {name}: a request asks for it first (line {places[0] + 1}), make_ahead does not name it')
    denoisers, unasked = denoisers_missing(text)
    unasked = [name for name, (kind, _) in found.items() if kind == 'UNASKED'] + [' with '.join(pair) for pair in unasked]
    for name, finish in denoisers:
        print(f"BAD NRD's {name} with {finish}: EnsureNrd is asked for it, make_ahead does not make its programs")
    for name in unasked:
        print(f'BAD {name}: make_ahead makes it, no request asks for it')
    past = past_make_pso(text)
    for function, line in past:
        print(f'BAD {function}: makes a program itself (line {line + 1}), not by MakePso: what was made ahead is not taken, and nobody is told')
    unseen = []
    taken = '!MakePso(front.pShaderBytecode, front.BytecodeLength, &signal->front)'
    if not past and [name for name, _ in past_make_pso(text.replace(taken, 'FAILED(device_->CreateComputePipelineState(&desc, IID_PPV_ARGS(signal->front.GetAddressOf())))'))] != ['EnsureNrd']:
        unseen.append('past MakePso')
        print("BAD the fault \"NRD's fronts made by EnsureNrd itself\" is not found")
    light, occlusion = '{nrd::Denoiser::REBLUR_SPECULAR, RT_NRD_FINISH_REFLECT}', '{nrd::Denoiser::REBLUR_SPECULAR_OCCLUSION, RT_NRD_FINISH_REFLECT_OCCLUSION}'
    without = text.replace(light + ',\n', '\n')
    pair = '#if defined(RENODX_NRD_PAIR)\n          {nrd::Denoiser::REBLUR_DIFFUSE_SPECULAR, RT_NRD_FINISH_PAIR},\n#endif\n'
    swapped = text.replace(light, light.replace('REFLECT}', 'REFLECT_OCCLUSION}')).replace(occlusion, occlusion.replace('REFLECT_OCCLUSION}', 'REFLECT}'))
    for fault, planted, count in (("NRD's REBLUR_SPECULAR taken out", without, 1), ("NRD's two reflection finishes swapped", swapped, 2),
                                  ("NRD's pair taken out", text.replace(pair, ''), 1), ("NRD's pair with the reflections' finish", text.replace('RT_NRD_FINISH_PAIR},', 'RT_NRD_FINISH_REFLECT},'), 1),
                                  ("NRD's pair in the recorder's build alone", text.replace(pair, pair.replace('RENODX_NRD_PAIR', 'RENODX_RECORDER')), 1)):
        if not denoisers and len(denoisers_missing(planted)[0]) != count:
            unseen.append(fault)
            print(f'BAD the fault "{fault}" is not found')
    more = text.replace(pair, pair.replace('REBLUR_DIFFUSE_SPECULAR', 'RELAX_DIFFUSE_SPECULAR') + pair)
    if not denoisers and not unasked and denoisers_missing(more) != ([], [('RELAX_DIFFUSE_SPECULAR', 'RT_NRD_FINISH_PAIR')]):
        unseen.append('a denoiser nobody asks for')
        print('BAD the fault "a denoiser on the list that nobody asks for" is not found')
    more = text.replace('      add_ahead(RT_NRD_FRONT_PAIR);\n', '      add_ahead(RT_NRD_FRONT_PAIR);\n      add_ahead(RT_NRD_FINISH_BOUNCE_SH_WINDOW);\n')
    if not unasked and 'RT_NRD_FRONT_PAIR' not in red and programs(more).get('RT_NRD_FINISH_BOUNCE_SH_WINDOW', ('',))[0] != 'UNASKED':
        unseen.append('a program nobody asks for')
        print('BAD the fault "a lab build\'s program on the player\'s list" is not found')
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
    failed = red or denoisers or unasked or past or unseen
    print(f'FAIL: {len(red)} programs, {len(denoisers)} denoisers, {len(unasked)} nobody asks for, {len(past)} past MakePso, {len(unseen)} faults not found' if failed
          else f'PASS, {len(FAULTS) + len(START_FAULTS) + 8} faults found')
    return 1 if failed else 0


sys.exit(main())
