/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The box of a thing's mesh in the mesh's own space (rt_core.hpp AskBoxes), from the corners of its capture, which are in the clip space
// of that frame's view: what the list of things finds a moved one by and drops an unseen one in view by [NV: dxvk-remix
// rtx_draw_call_tracker.cpp:263-264, :590-595].
Buffer<float4> captured : register(t0);
Texture2D<float4> vertices : register(t1);  // the same corners in the world, after rt_skies
RWBuffer<float4> boxes : register(u0);  // two a mesh: the smallest corner and 1 (0: no corner), the largest and 1 (rt_skies emptied it)

cbuffer rt_object_boxes : register(b0) {
  uint4 mesh;             // its first vertex, its vertices, its place in `boxes`, the width of `vertices`
  float4 clip_to_own[4];  // from where it was captured into its own space: three rows, then what is added (rt_core Host::clip_relative, no division)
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
    const float3 corner = float3(dot(clip_to_own[0], position), dot(clip_to_own[1], position), dot(clip_to_own[2], position)) + clip_to_own[3].xyz;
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
  const uint first_x = asuint(vertices.Load(int3(mesh.x % mesh.w, mesh.x / mesh.w, 0)).x);
  const bool emptied = (first_x & 0x7F800000u) == 0x7F800000u;
  boxes[mesh.z * 2u] = any_corner ? float4(low, 1.f) : 0.f;
  boxes[mesh.z * 2u + 1u] = any_corner ? float4(high, emptied ? 1.f : 0.f) : 0.f;
}
