"""check.py <build> <control build>: which rays of the helper pass leaves unasked (R-2609), read from the DXIL listings
build.ps1 writes into its headers (their #if 0 blocks). No GPU.

<build>: a build.ps1 output of this tree; <control build>: this tree's with RENODX_TW_CONTROL_DEFINES=
"CONTROL_SURFACE_LEAVES_CULLED CONTROL_SUN_START_TWO_STEPS".
A leaf without a micromap, or with its solid parts unknown opaque, is a non-opaque candidate: a query that culls those
(RAY_FLAG_CULL_NON_OPAQUE, 128 in its template flags) and never asks again goes through it. RTXPT culls none
(PathTracerBridgeDonut.hlsli:119-182); RTXDI only its conservative ray (RAB_VisibilityTest.hlsli:37).
1. No culled query over all the solids and leaves (instance mask 197, SOLID_THINGS, or one read at run time, SceneRays) in any kernel, but the direct light's
   conservative ray, which ends at its first hit (644, no other flags: rt_di_*, and rt_late_torches, whose reuse asks as the ground's
   picks were asked). It only picks: each kernel that lights by such a pick (LIGHTS) has a last ray to it that culls nothing.
2. Must fail 1: the control build's paths, bounce, reflections and SHaRC (640) and its trace (644).
3. The flat soldiers' boxes: a loop that asks them does not pass over them, a ray that may meet them asks them, a ray among the
   soldiers passes over them only where PASS_OVER says why, and each pass that lights by rays knows them.

  python -I test\\tw_rt_visibility_kind\\check.py <build> <control build>   (exit 0: all hold)
"""
import collections
import pathlib
import re
import sys

ALLOCATE = re.compile(r'(%\d+) = call i32 @dx\.op\.allocateRayQuery2?\(i32 \d+, i32 (\d+)')
TRACE = re.compile(r'@dx\.op\.rayQuery_TraceRayInline\(i32 179, i32 (%\d+), %dx\.types\.Handle %\d+, i32 [%\w.]+, i32 (\d+|%[\w.]+),')
CULL_NON_OPAQUE = 128
SOLID_THINGS = 197
CONSERVATIVE = ('rt_di_', 'rt_late_torches')
CONSERVATIVE_FLAGS = 644
LIGHTS = ('rt_di_shade', 'rt_late_torches')
FIRST_HIT = 4
FAULTY = ('rt_bounce', 'rt_path', 'rt_reflect', 'rt_sharc_update', 'rt_trace')
MEETS = re.compile(r'@dx\.op\.rayQuery_TraceRayInline\(i32 179, i32 (%\d+), %dx\.types\.Handle (%\d+), i32 ([%\w.]+), i32 (\d+|%[\w.]+),')
# the see-through layers' own scene (rt_hit_materials.hlsli see_through_scene: t0 space12), this frame's leaves and grass alone: no box is in it
LAYERS_SCENE = re.compile(r'(%\d+) = call %dx\.types\.Handle @dx\.op\.createHandleFromBinding\(i32 217, %dx\.types\.ResBind \{ i32 0, i32 0, i32 12, i8 0 \}')
ANNOTATED = re.compile(r'(%\d+) = call %dx\.types\.Handle @dx\.op\.annotateHandle\(i32 216, %dx\.types\.Handle (%\d+),')
COMMITS_BOX = re.compile(r'@dx\.op\.rayQuery_CommitProceduralPrimitiveHit\(i32 183, i32 (%\d+),')
SOLIDS, SKIP_TRIANGLES, SKIP_BOXES = 1, 256, 512
KNOW_BOXES = ('rt_ao_half', 'rt_bounce', 'rt_di_shade', 'rt_fog', 'rt_gi_', 'rt_lights', 'rt_path', 'rt_pt_', 'rt_pt_primary', 'rt_reflect',
              'rt_sharc_update', 'rt_smoke_light', 'rt_trace')
# their rays ask a structure of their own that holds one tree alone, never the scene (rt_tree_cards.hpp TOP_LEVEL)
OWN_SCENE = ('tree_card_bake',)
# the sun's rays with its own cards (rt_pt_primary: the trace's own sun part, rt_sun_pixel.hlsli), the smoke light's ray to the ground, and the
# hit read again by its record
PASS_OVER = ('rt_di_shade', 'rt_fog', 'rt_hit_', 'rt_late_sun', 'rt_probe', 'rt_pt_primary', 'rt_smoke_light', 'rt_trace')


def instances(mask):
  """A ray's instance mask; one read at run time (SceneRays) holds at least the solids and leaves."""
  return int(mask) if mask.isdigit() else SOLID_THINGS


def boxes(listings, fault=''):
  """The flat soldiers' boxes: what is wrong with a query, and the kernels whose rays meet them."""
  wrong, knowing = [], set()
  for stem, listing in listings.items():
    if stem in OWN_SCENE: continue
    for body in listing.split('\ndefine ')[1:]:
      flags, masks = {query: int(value) for query, value in ALLOCATE.findall(body)}, collections.defaultdict(int)
      layers = set(LAYERS_SCENE.findall(body))
      layers |= {handle for handle, made in ANNOTATED.findall(body) if made in layers}
      for query, scene, given, mask in MEETS.findall(body):
        if scene not in layers and not (given.isdigit() and int(given) & SKIP_BOXES): masks[query] |= instances(mask)
      commits = set(COMMITS_BOX.findall(body))
      asked = {query for query in commits if masks[query] & SOLIDS}
      if fault in ('skipped', 'passed'): flags.update({query: flags[query] | SKIP_BOXES for query in asked})
      if fault in ('unasked', 'passed'): commits, asked = commits - asked, set()
      if asked: knowing.add(stem)
      for query, value in flags.items():
        if query in commits and value & SKIP_BOXES: wrong.append(f'{stem}: a loop passes over the boxes it asks')
        if query not in commits and not value & (SKIP_BOXES | SKIP_TRIANGLES) and masks[query] & SOLIDS:
          wrong.append(f'{stem}: a ray meets boxes and does not know them')
        if (query not in commits and value & (SKIP_BOXES | SKIP_TRIANGLES | CULL_NON_OPAQUE) == SKIP_BOXES and masks[query] & SOLIDS
            and not stem.startswith(PASS_OVER)):
          wrong.append(f'{stem}: a ray among the soldiers passes over their boxes')
  return wrong, knowing


def without_last_ray(listings, fault=False):
  """The kernels that light by picks and ask no first-hit ray over the solids and leaves with the leaves in it."""
  wrong = []
  for stem, listing in listings.items():
    if not stem.startswith(LIGHTS): continue
    flags = {query: int(value) | (CULL_NON_OPAQUE if fault else 0) for query, value in ALLOCATE.findall(listing)}
    if not any(instances(mask) == SOLID_THINGS and flags.get(query, 0) & (FIRST_HIT | CULL_NON_OPAQUE) == FIRST_HIT for query, mask in TRACE.findall(listing)):
      wrong.append(f'{stem}: lights by a pick without a last ray that asks the leaves')
  return wrong


def culled(folder):
  found, others = collections.Counter(), collections.Counter()
  kernels = 0
  for header in sorted(folder.glob('*.h')):
    listing = header.read_text(errors='replace').split('#endif', 1)[0]
    flags = dict(ALLOCATE.findall(listing))
    kernels += bool(flags)
    for handle, mask in TRACE.findall(listing):
      if handle in flags and int(flags[handle]) & CULL_NON_OPAQUE and instances(mask) == SOLID_THINGS:
        found[header.stem] += 1
        others[header.stem] += int(flags[handle]) != CONSERVATIVE_FLAGS
  return found, others, kernels


now, others, kernels = culled(pathlib.Path(sys.argv[1]))
was, *_ = culled(pathlib.Path(sys.argv[2]))
failures = [f'{stem}: {count} culled queries' for stem, count in now.items()
            if others[stem] or not stem.startswith(CONSERVATIVE)]
if not kernels:
  failures.append('no kernel with a ray query in the build')
print(f'1. {kernels} kernels with ray queries; culled over solids and leaves: {dict(now)}')
missed = [name for name in FAULTY if not any(stem.startswith(name) for stem in was)]
print(f'2. control build: {len(was)} kernels cull ({sum(was.values())} queries)')
failures += [f'the control build does not show {name}*' for name in missed]
listings = {header.stem: header.read_text(errors='replace').split('#endif', 1)[0] for header in sorted(pathlib.Path(sys.argv[1]).glob('*.h'))}
failures += without_last_ray(listings)
if not all(any(line.startswith(name) for line in without_last_ray(listings, True)) for name in LIGHTS):
  failures.append('planted: last ray culls the leaves, nothing found')
wrong, knowing = boxes(listings)
failures += wrong + [f'no kernel {name}* knows the flat soldiers' for name in KNOW_BOXES if not any(stem.startswith(name) for stem in knowing)]
failures += [f'planted: boxes {fault}, nothing found' for fault in ('skipped', 'unasked', 'passed') if not boxes(listings, fault)[0]]
print(f'3. {len(knowing)} kernels know the flat soldiers')
for line in failures:
  print('FAIL ' + line)
print('PASS' if not failures else f'{len(failures)} failure(s)')
sys.exit(1 if failures else 0)
