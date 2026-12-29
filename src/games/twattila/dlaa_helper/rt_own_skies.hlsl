/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// rt_skies.cs_5_0.hlsl for corners that never pass the shared texture (rt_d3d12.hpp: the add-on's shared pieces): a new still capture that
// holds the camera and is larger than the view reaches, or is centred on it, is a sky. It casts no shadow: its corners go to not a number in
// the helper's own piece, before rt_scene_data reads them. One group a capture: its corners' bounds, then the test.
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_own_skies.h -Vn RT_OWN_SKIES.
RWByteAddressBuffer vertices_written : register(u6);

cbuffer Dispatch : register(b1) {
  uint first_vertex;
  uint vertex_count;
  uint2 unused;
  float3 camera;
  float reach;
};

static const uint GROUP_SIZE = 64u;

groupshared float3 lows[GROUP_SIZE];
groupshared float3 highs[GROUP_SIZE];

[numthreads(GROUP_SIZE, 1, 1)]
void main(uint thread : SV_GroupIndex) {
  float3 low = 1e30f;
  float3 high = -1e30f;
  [loop]
  for (uint index = thread; index < vertex_count; index += GROUP_SIZE) {
    const uint3 bits = vertices_written.Load3((first_vertex + index) * 16u);
    if (any((bits & 0x7F800000u) == 0x7F800000u)) continue;
    low = min(low, asfloat(bits));
    high = max(high, asfloat(bits));
  }
  lows[thread] = low;
  highs[thread] = high;
  GroupMemoryBarrierWithGroupSync();
  [unroll]
  for (uint step = GROUP_SIZE / 2u; step > 0u; step >>= 1) {
    if (thread < step) {
      lows[thread] = min(lows[thread], lows[thread + step]);
      highs[thread] = max(highs[thread], highs[thread + step]);
    }
    GroupMemoryBarrierWithGroupSync();
  }
  const float3 size = highs[0] - lows[0];
  // Centred on the camera across: a dome the game keeps around it, smaller than the view reaches (battles).
  const bool centred = all(abs((lows[0].xz + highs[0].xz) * 0.5f - camera.xz) <= 0.009999631f * max(size.x, size.z));
  if (any(camera < lows[0]) || any(camera > highs[0]) || (max(size.x, max(size.y, size.z)) <= reach && !centred)) return;
  [loop]
  for (uint emptied = thread; emptied < vertex_count; emptied += GROUP_SIZE) {
    vertices_written.Store4((first_vertex + emptied) * 16u, 0x7FC00000u);
  }
}
