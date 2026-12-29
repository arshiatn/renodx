/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What the reference's rays meet (rt_reference.hlsli: a slice's mask, RefPrimary, RefLightReaches, RefSunVisibility and
// REF_GRASS_HITS' counts) for tests.cpp's part 7: a wall across the view, cards before it in columns of ref_f / ref_a
// texels. Each texel's surface is the wall's; a column's texels are counted by what their rays answer.
#include "rt_reference.hlsli"

static const uint COUNTS = 14u;  // a column's
RWStructuredBuffer<uint> column_counts : register(u100);

[numthreads(8, 8, 1)]
void main(uint3 t : SV_DispatchThreadID) {
  if (t.x >= ref_f || t.y >= ref_g) return;
  const float place = (float)t.x + 0.5f;
  const uint column = (uint)(place * (float)ref_a / (float)ref_f);
  // The rays that go to the camera's place cross the cards up to 2 % nearer the middle than the wall: texels whose rays
  // meet another column's are left out.
  const float middle = 0.5f * (float)ref_f;
  if ((uint)((middle + (place - middle) * 0.97f) * (float)ref_a / (float)ref_f) != column) return;
  const float4 position = positions[t.xy];
  uint overflow = 0u;
  float3 surface;
  float3 normal;
  SurfacePoint surface_point;
  bool inside;
  bool masked;
  const uint first = RefPrimary(t.xy, position, surface, normal, surface_point, inside, masked, overflow);
  const float3 wall_normal = float3(0.f, 0.f, -1.f);
  const float3 origin = RefOffset(position.xyz, wall_normal);
  const float3 to_light = lights[0].xyz - origin;
  const bool light_seen = RefLightReaches(0u, origin, normalize(to_light), length(to_light), false, 0.f, overflow);
  const bool sun_seen = RefSunVisibility(origin, wall_normal, RefSunPoint(0.f), false, overflow) > 0.f;
  uint counts[COUNTS] = {1u, first == 0u ? 1u : 0u, first == 1u ? 1u : 0u, first == 2u ? 1u : 0u, light_seen ? 1u : 0u, sun_seen ? 1u : 0u, overflow,
                         0u, 0u, 0u, 0u, 0u, 0u, 0u};
#if defined(REF_GRASS_HITS)
  counts[7] = ref_grass_hits[REF_RAY_CAMERA].y;
  counts[8] = ref_grass_hits[REF_RAY_CAMERA].z;
  counts[9] = ref_grass_hits[REF_RAY_LIGHT].y;
  counts[10] = ref_grass_hits[REF_RAY_LIGHT].z;
  counts[11] = ref_grass_hits[REF_RAY_SUN].y;
  counts[12] = ref_grass_hits[REF_RAY_SUN].z;
#endif
  counts[13] = (RefSunVisibility(origin, wall_normal, RefSunPoint(0.f), true, overflow) > 0.f) ? 1u : 0u;  // after the counts above: its rays are not in them
  for (uint index = 0u; index < COUNTS; ++index) {
    if (counts[index] != 0u) InterlockedAdd(column_counts[column * COUNTS + index], counts[index]);
  }
}
