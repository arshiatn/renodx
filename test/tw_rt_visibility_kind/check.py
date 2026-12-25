"""check.py <build> <control build>: which rays of the helper pass leaves unasked (R-2609), read from the DXIL listings
build.ps1 writes into its headers (their #if 0 blocks). No GPU.

<build>: a build.ps1 output of this tree; <control build>: this tree's with RENODX_TW_CONTROL_DEFINES=
"CONTROL_SURFACE_LEAVES_CULLED CONTROL_SUN_START_TWO_STEPS".
A leaf without a micromap, or with its solid parts unknown opaque, is a non-opaque candidate: a query that culls those
(RAY_FLAG_CULL_NON_OPAQUE, 128 in its template flags) and never asks again goes through it. RTXPT culls none
(PathTracerBridgeDonut.hlsli:119-182); RTXDI only its conservative ray (RAB_VisibilityTest.hlsli:37).
1. No culled query over all the solids and leaves (instance mask 197, SOLID_THINGS, or one read at run time, SceneRays) in any kernel, but the direct light's
   conservative ray (644: rt_di_*).
2. Must fail 1: the control build's paths, bounce, reflections and SHaRC (640) and its trace (644).

  python -I test\\tw_rt_visibility_kind\\check.py <build> <control build>   (exit 0: both hold)
"""
import collections
import pathlib
import re
import sys

ALLOCATE = re.compile(r'(%\d+) = call i32 @dx\.op\.allocateRayQuery2?\(i32 \d+, i32 (\d+)')
TRACE = re.compile(r'@dx\.op\.rayQuery_TraceRayInline\(i32 179, i32 (%\d+), %dx\.types\.Handle %\d+, i32 [%\w.]+, i32 (\d+|%[\w.]+),')
CULL_NON_OPAQUE = 128
SOLID_THINGS = 197
CONSERVATIVE = ('rt_di_',)
FAULTY = ('rt_bounce', 'rt_path', 'rt_reflect', 'rt_reuse', 'rt_sharc_update', 'rt_trace')


def culled(folder):
  found = collections.Counter()
  kernels = 0
  for header in sorted(folder.glob('*.h')):
    listing = header.read_text(errors='replace').split('#endif', 1)[0]
    flags = dict(ALLOCATE.findall(listing))
    kernels += bool(flags)
    for handle, mask in TRACE.findall(listing):
      if handle in flags and int(flags[handle]) & CULL_NON_OPAQUE and (not mask.isdigit() or int(mask) == SOLID_THINGS):
        found[header.stem] += 1
  return found, kernels


now, kernels = culled(pathlib.Path(sys.argv[1]))
was, _ = culled(pathlib.Path(sys.argv[2]))
failures = [f'{stem}: {count} culled queries' for stem, count in now.items() if not stem.startswith(CONSERVATIVE)]
if not kernels:
  failures.append('no kernel with a ray query in the build')
print(f'1. {kernels} kernels with ray queries; culled over solids and leaves: {dict(now)}')
missed = [name for name in FAULTY if not any(stem.startswith(name) for stem in was)]
print(f'2. control build: {len(was)} kernels cull ({sum(was.values())} queries)')
failures += [f'the control build does not show {name}*' for name in missed]
for line in failures:
  print('FAIL ' + line)
print('PASS' if not failures else f'{len(failures)} failure(s)')
sys.exit(1 if failures else 0)
