"""scan.py <repository> <dxc.exe> <RTXDI-Library's Include> <scratch folder>: Path Tracing SER's ray generation shader reads
back nothing that its own thread wrote before a reorder. No card.

src: hlsl-specs proposals/0027-shader-execution-reordering.md, "Memory coherence and visibility": a UAV store on one side of a
reorder point is seen by a non-atomic read on the other side only with [reordercoherent] and Barrier(UAV_MEMORY, REORDER_SCOPE).
The helper has neither: PathTraceTexel holds the rays' start and the normal across the paths in these builds (rt_path.hlsli).

Each of build.ps1's three SER builds goes through dxc's preprocessor; in PathTraceTexel's text the textures that keep the start
(surface_origin, surface_origins) and the normal (surface_normal) may then only be written; the last frame's set
(surface_origins[1u - set]) is not this thread's and may be read. Rules:
- the SER build of ReSTIR GI's sample: written, never read; the other two (no pass behind them asks for either any more): neither;
- the compute build of ReSTIR GI's sample (no reorder) reads them back, so the scan sees such a read;
- planted: the smoke's start read back in every build of ReSTIR GI's sample: RED in the SER build that takes it, there alone.

  python -I test\\tw_rt_ser_reads\\scan.py . bin\\dxc.exe build\\downloads\\rtxdi\\extracted\\RTXDI-Library-b67f61cd\\Include <folder>
"""
import pathlib
import re
import subprocess
import sys

repository, dxc, rtxdi, scratch = (pathlib.Path(argument).resolve() for argument in sys.argv[1:5])
helper = repository / 'src/games/twattila/dlaa_helper'
scratch.mkdir(parents=True, exist_ok=True)
SER = ('-T', 'lib_6_9', '-D', 'OPACITY_MICROMAPS', '-D', 'PATH_REORDER')
BUILDS = {
    'ser': ('rt_path_ser.lib_6_9.hlsl', SER),
    'ser_one': ('rt_path_ser.lib_6_9.hlsl', (*SER, '-D', 'PATH_ONE_SAMPLE')),
    'ser_gi': ('rt_path_ser.lib_6_9.hlsl', (*SER, '-D', 'PATH_ONE_SAMPLE', '-D', 'GI_RTXDI')),
    'compute_gi': ('rt_path.cs_6_5.hlsl', ('-T', 'cs_6_5', '-E', 'main', '-D', 'PATH_ONE_SAMPLE', '-D', 'GI_RTXDI')),
}
KEPT = re.compile(r'\b(surface_origins\s*\[(?!1u - set\])[^\]]*\]|surface_origin|surface_normal)\s*\[[^\]]*\]\s*(=(?!=))?')
GUARD = '#if defined(GI_RTXDI) && !defined(PATH_REORDER)\n    float3 smoke_start = '


def reads(name, folder):
  """How often PathTraceTexel writes the kept textures in this build, and its lines that read them."""
  shader, arguments = BUILDS[name]
  out = scratch / f'{name}_{folder.name}.i'
  out.unlink(missing_ok=True)
  run = subprocess.run([str(dxc), '-nologo', *arguments, '-D', 'PATH_REGIR', '-I', str(helper), '-I', str(rtxdi), '-P', '-Fi', str(out), str(folder / shader)],
                       stdin=subprocess.DEVNULL, capture_output=True, text=True, errors='replace')
  if run.returncode != 0 or not out.exists():
    sys.exit(f'FAIL {name}: the preprocessor ended with {run.returncode}: {(run.stderr + run.stdout)[:600]}')
  text = '\n'.join(line for line in out.read_text(encoding='utf-8', errors='replace').splitlines() if not line.startswith('#'))
  start = re.search(r'^void PathTraceTexel\(uint2 id\) \{$', text, re.M)
  if start is None:
    sys.exit(f'FAIL {name}: no PathTraceTexel')
  body = text[start.start():text.index('\n}', start.start())]
  uses = list(KEPT.finditer(body))
  return sum(1 for use in uses if use[2]), [body[body.rfind('\n', 0, use.start()) + 1:body.find('\n', use.end())].strip() for use in uses if not use[2]]


failures = 0


def report(right, text):
  global failures
  failures += not right
  print(('PASS ' if right else 'FAIL ') + text)


source = (helper / 'rt_path.hlsli').read_text(encoding='utf-8')
planted = scratch / 'planted'
planted.mkdir(exist_ok=True)
if source.count(GUARD) != 1:
  sys.exit(f"FAIL the planted fault's text stands {source.count(GUARD)} times in rt_path.hlsli")
(planted / 'rt_path.hlsli').write_text(source.replace(GUARD, GUARD.replace(' && !defined(PATH_REORDER)', '')), encoding='utf-8')
(planted / 'rt_path_ser.lib_6_9.hlsl').write_text((helper / 'rt_path_ser.lib_6_9.hlsl').read_text(encoding='utf-8'), encoding='utf-8')
for build, kept in (('ser', False), ('ser_one', False), ('ser_gi', True)):
  writes, lines = reads(build, helper)
  report((writes >= 2 if kept else writes == 0) and not lines, f'{build}: {writes} writes, {len(lines)} reads behind them {lines}')
writes, lines = reads('compute_gi', helper)
report(writes >= 2 and len(lines) >= 3, f'compute_gi, no reorder: {writes} writes, {len(lines)} reads (the start twice, the normal)')
for build, wanted in (('ser', 0), ('ser_one', 0), ('ser_gi', 3)):  # the start, and the normal twice where it leaves a sheet by the back
  writes, lines = reads(build, planted)
  report(len(lines) == wanted, f"planted, the smoke's start read back: {build} {len(lines)} reads, {wanted} wanted")
print('SER READS ' + ('PASS' if failures == 0 else f'FAIL {failures}'))
sys.exit(1 if failures else 0)
