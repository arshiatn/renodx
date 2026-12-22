/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A probe for rt_sun_light.hlsli in the helper's own scene (R-2545, bars A-8b and A-8c). It needs a recorded frame, so the
// helper has to run it: in rt_trace's place, with rt_trace's bindings, `probe` (11 uints, cleared) at u26 and a readback.
//   A-8b  the function form = rt_sun_pixel.hlsli at every pixel: DIFFERENT_V and DIFFERENT_COLOUR 0. One ray a pixel under Ray
//         Reconstruction (shadow_rays 1; SIGMA's points come from its blue noise, which the memory never uses).
//   A-8c  16 points of the disk a pixel, for each of 4 kinds the pixels and those where the exact V > 0 and the solid ray says
//         blocked: 0, with at least 1,000 pixels of the kind (else unjudged). In both states of Light Through Leaves and of
//         Banners Without Self-Shadows.
// Planted, must fail A-8c: -D CONTROL_SUN_SOLID_ALL, -D CONTROL_SUN_SOLID_MASK.
#include "../../src/games/twattila/dlaa_helper/rt_scene.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_camera.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_sun.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_sun_light.hlsli"

RWStructuredBuffer<uint> probe : register(u26);
static const uint DIFFERENT_V = 0u;
static const uint DIFFERENT_COLOUR = 1u;
static const uint COMPARED = 2u;
static const uint KINDS = 3u;  // then for each kind: pixels, wrongly blocked ones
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
  const float seen = SunSeen(pixel, SunLightPoint(float2(Random(uint4(id.xy, frame, DIM_SUN_DISK)), Random(uint4(id.xy, frame, DIM_SUN_DISK + 1u)))), colour, smoke);
  InterlockedAdd(probe[COMPARED], 1u);
  if (asuint(seen) != asuint(sun_visibility)) InterlockedAdd(probe[DIFFERENT_V], 1u);
  // tint_out is 1 - V x colour / V: two roundings.
  if (seen > 0.f && any(abs((1.f - colour) - tint_out) > 2.4e-7f)) InterlockedAdd(probe[DIFFERENT_COLOUR], 1u);

  bool met[4] = {false, false, false, false};
  bool wrong[4] = {false, false, false, false};
  [loop]
  for (uint point_index = 0u; point_index < POINTS; ++point_index) {
    const float2 uv = float2((point_index + 0.5f) / POINTS, frac(point_index * 0.61803399f + Random(uint4(id.xy, frame, DIM_SUN_DISK + 2u))));
    const float3 direction = SunLightPoint(uv);
    const float3 start = SunStart(pixel, direction);
    const uint kind = pixel.turned_away ? FROM_BEHIND : KindMet(start, direction);
    if (kind == 4u) continue;
    met[kind] = true;
    if (SunSeen(pixel, direction, colour, smoke) > 0.f && !SunSeenConservative(start, direction, pixel.turned_away)) wrong[kind] = true;
  }
  [unroll]
  for (uint kind = 0u; kind < 4u; ++kind) {
    if (met[kind]) InterlockedAdd(probe[KINDS + 2u * kind], 1u);
    if (wrong[kind]) InterlockedAdd(probe[KINDS + 2u * kind + 1u], 1u);
  }
}
