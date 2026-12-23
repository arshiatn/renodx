/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A probe for rt_sun_light.hlsli in the helper's own scene (R-2545, bars A-8b and A-8c). It needs a recorded frame, so the
// helper has to run it: in rt_trace's place, with rt_trace's bindings, `probe` (23 uints, cleared) at u131 and a readback.
// u131: no shader of the helper has it (run.ps1 looks); u26, its first place, is ReSTIR GI's reservoir texture (rt_path.hlsli).
//   A-8b  the function form = rt_sun_pixel.hlsli at every pixel: DIFFERENT_V and DIFFERENT_COLOUR 0. One ray a pixel under Ray
//         Reconstruction (shadow_rays 1; SIGMA's points come from its blue noise, which the memory never uses).
//   A-8c  16 points of the disk a pixel, for each of 4 kinds the pixels and those where the exact V > 0 and the solid ray says
//         blocked (BLOCKED): 0, with at least 1,000 pixels of the kind (else unjudged). In both states of Light Through Leaves
//         and of Banners Without Self-Shadows. Twice: the solid ray from its own start, and from the one start a pixel keeps in
//         the memory for its neighbours and the next frame (KEPT_BLOCKED).
//         Counted apart, not in the bar, reported: LEAK, KEPT_LEAK. The exact ray goes on 1 cm past each cloth or swaying leaf
//         (SunRay) and so passes a solid plate right behind one; there the solid ray is the right one of the two.
// Planted, must fail A-8c: -D CONTROL_SUN_SOLID_ALL, -D CONTROL_SUN_SOLID_MASK.
#include "../../src/games/twattila/dlaa_helper/rt_scene.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_camera.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_sun.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_sun_light.hlsli"

RWStructuredBuffer<uint> probe : register(u131);
static const uint DIFFERENT_V = 0u;
static const uint DIFFERENT_COLOUR = 1u;
static const uint COMPARED = 2u;
static const uint KINDS = 3u;  // then for each kind the pixels: all, and the four below
static const uint BLOCKED = 1u;
static const uint LEAK = 2u;
static const uint KEPT_BLOCKED = 3u;
static const uint KEPT_LEAK = 4u;
static const uint COUNTS = 5u;
static const uint CLOTH = 0u;
static const uint LEAF_CANOPY = 1u;
static const uint LEAF_SWAYING = 2u;
static const uint FROM_BEHIND = 3u;
static const uint POINTS = 16u;

// The kind of the first thing on the sun's way, 4: another one or none.
uint KindMet(float3 origin, float3 direction) {
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = 1.0e4f;
  TRACE_NEAREST_REACHING(query, ray, NO_GRASS_SMOKE)
  if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return 4u;
  const uint record_flags = records[query.CommittedInstanceID() + query.CommittedGeometryIndex()].z >> 16;
  if ((record_flags & RECORD_GRASS) != 0u) return 4u;
  if ((record_flags & RECORD_LEAF) != 0u) return LEAF_CANOPY;
  if ((record_flags & RECORD_MASKED) != 0u) return LEAF_SWAYING;
  return ((record_flags & RECORD_THIN) != 0u) ? CLOTH : 4u;
}

// Whether the exact ray's own steps pass a solid thing: SunRay's walk, with what each step leaves out looked at.
bool StepsOverSolid(SunPixel pixel, float3 origin, float3 direction) {
  // SunRay asks the leaves' own meshes apart from the rest, except from a banner.
  const uint instances = (pixel.sheet != NO_SHEET && (flags & SHEETS_UNSELFED) != 0u) ? NO_GRASS_SMOKE : (NO_GRASS_SMOKE & NO_LEAVES);
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = 1.0e4f;
  float left_out_to = 0.f;
  [loop]
  for (uint met_things = 0u; met_things < 4u * THIN_HITS; ++met_things) {
    TRACE_NEAREST_REACHING(query, ray, instances)
    if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return false;
    const float met = query.CommittedRayT();
    const bool blocks = SunBlocks(records[query.CommittedInstanceID() + query.CommittedGeometryIndex()].z >> 16, met);
    if (met <= left_out_to) {
      if (blocks) return true;
    } else {
      if (blocks) return false;
      left_out_to = met + 0.01f;
    }
    ray.TMin = met;
  }
  return false;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= width || id.y >= height) return;
  const float4 position = positions[id.xy];
  if (position.w <= 0.f || sun[uint2(0, 0)].w == 0.f || (flags & SUN_SHADOWS) == 0u) return;
  SceneRayFlags();
  const bool filtered = false;
  const bool on_disk = sun_cone > 0.f;
  const bool near_grass = grass_shadow_range <= 0.f || position.w <= grass_shadow_range;
#define RT_SUN_PIXEL_BODY
#include "../../src/games/twattila/dlaa_helper/rt_sun_pixel.hlsli"
#undef RT_SUN_PIXEL_BODY

  const SunPixel pixel = SunPixelAt(int2(id.xy), position, near_grass);
  float3 colour;
  float smoke;
  const float3 shown = SunLightPoint(sun[uint2(0, 0)].xyz, float2(Random(uint4(id.xy, frame, DIM_SUN_DISK)), Random(uint4(id.xy, frame, DIM_SUN_DISK + 1u))));
  const float seen = SunSeen(pixel, PixelSunStart(pixel.position, pixel.normal, shown), shown, colour, smoke);
  InterlockedAdd(probe[COMPARED], 1u);
  if (asuint(seen) != asuint(sun_visibility)) InterlockedAdd(probe[DIFFERENT_V], 1u);
  // tint_out is 1 - V x colour / V: two roundings.
  if (seen > 0.f && any(abs((1.f - colour) - tint_out) > 2.4e-7f)) InterlockedAdd(probe[DIFFERENT_COLOUR], 1u);

  // As the memory keeps it (R16G16B16A16_FLOAT, from the pixel's position; rt_di_initial.hlsl).
  float3 kept_start = PixelSunStart(pixel.position, pixel.normal, sun[uint2(0, 0)].xyz);
  if (OnTracedGround(pixel.position)) kept_start += pixel.normal * (length(kept_start - position.xyz) * (1.f / 1024.f));
  kept_start = position.xyz + f16tof32(f32tof16(kept_start - position.xyz));
  uint found[4] = {0u, 0u, 0u, 0u};  // a bit for each count
  [loop]
  for (uint point_index = 0u; point_index < POINTS; ++point_index) {
    const float2 uv = float2((point_index + 0.5f) / POINTS, frac(point_index * 0.61803399f + Random(uint4(id.xy, frame, DIM_SUN_DISK + 2u))));
    const float3 direction = SunLightPoint(sun[uint2(0, 0)].xyz, uv);
    const float3 start = PixelSunStart(pixel.position, pixel.normal, direction);
    const uint kind = (dot(depth_normal, direction) < 0.f) ? FROM_BEHIND : KindMet(start, direction);
    if (kind == 4u) continue;
    found[kind] |= 1u;
    if (SunSeen(pixel, start, direction, colour, smoke) > 0.f && !SunSeenConservative(start, direction)) {
      found[kind] |= StepsOverSolid(pixel, start, direction) ? (1u << LEAK) : (1u << BLOCKED);
    }
    // The memory's final ray starts at the kept start too (rt_di_shade).
    if (SunSeen(pixel, kept_start, direction, colour, smoke) > 0.f && !SunSeenConservative(kept_start, direction)) found[kind] |= StepsOverSolid(pixel, kept_start, direction) ? (1u << KEPT_LEAK) : (1u << KEPT_BLOCKED);
  }
  [unroll]
  for (uint kind = 0u; kind < 4u; ++kind) {
    [unroll]
    for (uint count = 0u; count < COUNTS; ++count) {
      if ((found[kind] & (1u << count)) != 0u) InterlockedAdd(probe[KINDS + COUNTS * kind + count], 1u);
    }
  }
}
