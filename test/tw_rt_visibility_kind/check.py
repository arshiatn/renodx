"""check.py <build> <control build>: which rays of the helper pass leaves unasked (R-2609), read from the DXIL listings
build.ps1 writes into its headers (their #if 0 blocks). No GPU.

<build>: a build.ps1 output of this tree; <control build>: this tree's with RENODX_TW_CONTROL_DEFINES=
"CONTROL_SURFACE_LEAVES_CULLED".
A leaf without a micromap, or with its solid parts unknown opaque, is a non-opaque candidate: a query that culls those
(RAY_FLAG_CULL_NON_OPAQUE, 128 in its template flags) and never asks again goes through it. RTXPT culls none
(PathTracerBridgeDonut.hlsli:119-182); RTXDI only its conservative ray (RAB_VisibilityTest.hlsli:37).
1. No culled query over all the solids and leaves (instance mask 197, NO_GRASS_SMOKE) in any kernel, but the direct light's
   conservative ray (644: rt_di_*, and the fused rt_pt_primary_f*).
   The sun on surfaces turned away from it (rt_sun_pixel.hlsli, OccludedSolid) still asks solid things alone: one accept-first
   culled query (644) a trace kernel (rt_trace*, rt_pt_primary*). Its nearest ones (640) are the paths' fault here too.
2. Must fail 1: the control build's paths, bounce, reflections, SHaRC and trace.

  python -I test\\tw_rt_visibility_kind\\check.py <build> <control build>   (exit 0: both hold)
"""
import collections
import pathlib
import re
import sys

ALLOCATE = re.compile(r'(%\d+) = call i32 @dx\.op\.allocateRayQuery2?\(i32 \d+, i32 (\d+)')
TRACE = re.compile(r'@dx\.op\.rayQuery_TraceRayInline\(i32 179, i32 (%\d+), %dx\.types\.Handle %\d+, i32 [%\w.]+, i32 (\d+),')
CULL_NON_OPAQUE = 128
NO_GRASS_SMOKE = 197
CONSERVATIVE = ('rt_di_', 'rt_pt_primary_f')
TURNED_AWAY = ('rt_trace', 'rt_pt_primary')  # one accept-first culled query each
ACCEPT_FIRST = 4
FAULTY = ('rt_bounce', 'rt_path', 'rt_reflect', 'rt_reuse', 'rt_sharc_update', 'rt_trace')


def culled(folder):
  found = collections.Counter()
  kernels = 0
  for header in sorted(folder.glob('*.h')):
    listing = header.read_text(errors='replace').split('#endif', 1)[0]
    flags = dict(ALLOCATE.findall(listing))
    kernels += bool(flags)
    for handle, mask in TRACE.findall(listing):
      if handle in flags and int(flags[handle]) & CULL_NON_OPAQUE and int(mask) == NO_GRASS_SMOKE:
        found[header.stem, bool(int(flags[handle]) & ACCEPT_FIRST)] += 1
  return found, kernels


now, kernels = culled(pathlib.Path(sys.argv[1]))
was, _ = culled(pathlib.Path(sys.argv[2]))
failures = [f'{stem}: {count} culled queries ({"any" if any_hit else "nearest"} hit)' for (stem, any_hit), count in now.items()
            if not (any_hit and stem.startswith(CONSERVATIVE)) and not (any_hit and count == 1 and stem.startswith(TURNED_AWAY))]
if not kernels:
  failures.append('no kernel with a ray query in the build')
print(f'1. {kernels} kernels with ray queries; culled over solids and leaves: { {stem: count for (stem, _), count in now.items()} }')
missed = [name for name in FAULTY if not any(stem.startswith(name) for stem, any_hit in was if not any_hit or not name.startswith(TURNED_AWAY))]
print(f'2. control build: {len({stem for stem, _ in was})} kernels cull ({sum(was.values())} queries)')
failures += [f'the control build does not show {name}*' for name in missed]
for line in failures:
  print('FAIL ' + line)
print('PASS' if not failures else f'{len(failures)} failure(s)')
sys.exit(1 if failures else 0)
