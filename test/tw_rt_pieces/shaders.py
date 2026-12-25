"""shaders.py <repository> <out.inc>: rt_sway, rt_skies and rt_own_skies as C++ over hlsl_as_cpp.hpp, a namespace each: their own text but for registers,
semantics, attributes and swizzles. rt_sway also with each planted fault; a text that is not there once stops the build."""
import pathlib, re, sys

ROOT, OUT = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
GAME = ROOT / 'src/games/twattila'


def shader(name, faults=()):
    text = (GAME / name).read_text(encoding='utf-8').replace('\r\n', '\n')
    for old, new in faults:
        if text.count(old) != 1:
            sys.exit(f'{name}: {text.count(old)} times, not once: {old[:90]!r}')
        text = text.replace(old, new)
    text = re.sub(r'//[^\n]*', '', re.sub(r'/\*.*?\*/', '', text, flags=re.S))
    text = re.sub(r'cbuffer\s+\w+\s*:\s*register\(b\d\)\s*\{(.*?)\n\}\s*;?', r'\1', text, flags=re.S)  # its members: the namespace's
    text = re.sub(r'\s*:\s*register\(\w+\)', '', text)
    text = re.sub(r'\s*:\s*SV_\w+', '', text)
    text = re.sub(r'^\s*\[(?:numthreads\([^\]]*\)|loop|unroll|branch|flatten)\]\s*$', '', text, flags=re.M)
    text = text.replace('groupshared ', 'static ')
    text = re.sub(r'\.([xyzw]{2,4})\b(?!\()', r'.\1()', text)
    return re.sub(r'\bvoid main\(', 'void Main(', text)


KEPT_MARK = '      if (arguments.Load(last_word) == 0u) {\n'
KEPT_SLOT = '    const uint to = instantiated ? slot * 32u : built_arguments + (slot * 64u);\n'
START = '(run_group.z + run_group.w + countbits(run_before.x) + countbits(run_before.y))'
RUN_PLACES = [
    ('static const uint GROUPS = 96u;\n', 'static const uint RUN_PLACES = 72u;\nstatic const uint GROUPS = 96u;\n'),
    (KEPT_SLOT, '    const uint4 run_firsts = uint4(0u, grass_first, grass_end, units_end);\n'
                '    for (uint run = 0u; run < 4u; ++run) {\n'
                '      if (index == run_firsts[run]) counts.Store(RUN_PLACES + (run * 4u), instantiated ? slot : counts.Load(CLAS_COUNTS + 4u) + slot);\n'
                '    }\n' + KEPT_SLOT),
    (START, 'counts.Load(RUN_PLACES + (blas * 4u))'),
]
PARTS = {
    'sway': shader('dlaa_helper/rt_sway.cs_6_5.hlsl'),
    # Today's exceptions left in: a marked first cluster stays.
    'sway_exceptions': shader('dlaa_helper/rt_sway.cs_6_5.hlsl', [
        (KEPT_MARK, KEPT_MARK.replace('== 0u)', '== 0u || cluster == 0u || cluster == grass_first || cluster == grass_end || cluster == units_end)'))]),
    # Without them the run's start still written by its first cluster alone: an old number once that one is cut.
    'sway_run_places': shader('dlaa_helper/rt_sway.cs_6_5.hlsl', RUN_PLACES),
    'skies': shader('rt_skies.cs_5_0.hlsl'),
    'own_skies': shader('dlaa_helper/rt_own_skies.hlsl'),
    # The centred test left out: a battle's dome, smaller than the view reaches, stays.
    'own_skies_not_centred': shader('dlaa_helper/rt_own_skies.hlsl', [(' <= reach && !centred)', ' <= reach)')]),
}
OUT.write_text('// Written by shaders.py.\n' + ''.join(f'namespace {name} {{\nusing namespace hlsl;\n{text}\n}}  // namespace {name}\n' for name, text in PARTS.items()), encoding='utf-8')
print('shaders.py:', ', '.join(PARTS))
