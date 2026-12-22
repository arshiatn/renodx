/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The nearest and the farthest depth in a level of the terrain bake (rt_terrain_bake.hpp BeginFrame): the ground's highest and
// lowest place. Every fourth texel each way: what lies between is within the range's margin.
// Both as bits: a depth's order is that of its bits. `found` starts as (the largest, 0).

#define STRIDE 4u
#define GROUP  32u

Texture2D<float> level_depth : register(t0);
RWByteAddressBuffer found : register(u0);

groupshared uint nearest;
groupshared uint farthest;

[numthreads(GROUP, GROUP, 1)] void main(uint3 id : SV_DispatchThreadID, uint index : SV_GroupIndex) {
  if (index == 0u) {
    nearest = 0xFFFFFFFFu;
    farthest = 0u;
  }
  GroupMemoryBarrierWithGroupSync();
  float depth = level_depth.Load(int3((id.xy * STRIDE) + (STRIDE / 2u), 0));
  // 0: past the texture; 1: nothing drawn.
  if (depth > 0.f && depth < 1.f) {
    InterlockedMin(nearest, asuint(depth));
    InterlockedMax(farthest, asuint(depth));
  }
  GroupMemoryBarrierWithGroupSync();
  if (index == 0u && farthest != 0u) {
    found.InterlockedMin(0u, nearest);
    found.InterlockedMax(4u, farthest);
  }
}
