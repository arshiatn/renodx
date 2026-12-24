/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The box of a thing's mesh in the mesh's own space (rt_core.hpp AskBoxes), from the corners of its capture, which are in the clip space
// of that frame's view: what the list of things finds a moved one by and drops an unseen one in view by [NV: dxvk-remix
// rtx_draw_call_tracker.cpp:263-264, :590-595].
Buffer<float4> captured : register(t0);
RWBuffer<float4> boxes : register(u0);  // two a mesh: the smallest corner and 1 (0: no corner), the largest

cbuffer rt_object_boxes : register(b0) {
  uint4 mesh;             // its first vertex, its vertices, its place in `boxes`
  float4 clip_to_own[4];  // from where it was captured into its own space (rows, w last)
};

static const uint GROUP_SIZE = 64u;
groupshared float3 lows[GROUP_SIZE];
groupshared float3 highs[GROUP_SIZE];

[numthreads(GROUP_SIZE, 1, 1)]
void main(uint thread : SV_GroupIndex) {
  const float largest = 3.402823466e+38f;
  float3 low = largest;
  float3 high = -largest;
  [loop]
  for (uint index = thread; index < mesh.y; index += GROUP_SIZE) {
    const float4 position = captured[mesh.x + index];
    const float4 own = float4(dot(clip_to_own[0], position), dot(clip_to_own[1], position), dot(clip_to_own[2], position), dot(clip_to_own[3], position));
    const float3 corner = own.xyz / own.w;
    // By its bits: the compiler may take isfinite away.
    if (any((asuint(corner) & 0x7F800000u) == 0x7F800000u)) continue;
    low = min(low, corner);
    high = max(high, corner);
  }
  lows[thread] = low;
  highs[thread] = high;
  GroupMemoryBarrierWithGroupSync();
  if (thread != 0u) return;
  [loop]
  for (uint other = 1u; other < GROUP_SIZE; ++other) {
    low = min(low, lows[other]);
    high = max(high, highs[other]);
  }
  const bool any_corner = low.x <= high.x;
  boxes[mesh.z * 2u] = any_corner ? float4(low, 1.f) : 0.f;
  boxes[mesh.z * 2u + 1u] = any_corner ? float4(high, 0.f) : 0.f;
}
