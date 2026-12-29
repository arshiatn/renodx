/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The boxes of a request's new placed meshes (dlaa_helper/rt_d3d12.hpp, right after rt_scene_data.cs_6_5.hlsl): the
// smallest and largest corner in the mesh's own space (its first instance's rows undone), by record, once a mesh.
// rt_place.cs_6_5.hlsl asks them whether a kept instance is in view (rt_kept_view.hlsli). The triangles the scene data left
// out (not numbers) do not count. A group a capture.
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_kept_boxes.h -Vn RT_KEPT_BOXES.

#include "./rt_scene_pieces.hlsli"

ByteAddressBuffer rows_streamed : register(t7);  // the placed draws' rows, 16 bytes a texel
// Per capture, three each: first vertex, vertex count, ...; record, ..., its bridge flags; ..., ..., its rows' first texel (rt_scene_data.cs_6_5.hlsl).
StructuredBuffer<uint4> capture_table : register(t8);
// Two a record: the smallest corner and 1 (0: no box), the largest and how many triangles the mesh has (rt_fire_inputs.hlsli).
RWStructuredBuffer<float4> kept_boxes_written : register(u8);

cbuffer Dispatch : register(b1) {
  uint static_records;  // the placed meshes' records are below it
};

static const uint CAPTURE_DYNAMIC = 2u;    // dlaa_bridge.h RT_DYNAMIC
static const uint CAPTURE_INSTANCED = 8u;  // RT_INSTANCED
static const uint GROUP = 64u;
static const uint EXPONENT = 0x7F800000u;

groupshared float3 lows[GROUP];
groupshared float3 highs[GROUP];

[numthreads(GROUP, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
  const uint4 capture = capture_table[group.x * 3u];
  const uint4 placement = capture_table[group.x * 3u + 1u];
  const bool placed = (placement.w & (CAPTURE_DYNAMIC | CAPTURE_INSTANCED)) == CAPTURE_INSTANCED && placement.x < static_records;
  const float largest = 3.402823466e+38f;
  float3 low = largest;
  float3 high = -largest;
  const uint count = placed ? capture.y : 0u;
  // Its first instance's rows (rt_d3d12.hpp built_placed): the corners back in the mesh's
  // own space, or a turned house's box is up to 1.4 times as wide as the house and reaches into the view after the game's has left.
  const uint rows = capture_table[group.x * 3u + 2u].z * 16u;
  const float4 row0 = asfloat(rows_streamed.Load4(rows));
  const float4 row1 = asfloat(rows_streamed.Load4(rows + 16u));
  const float4 row2 = asfloat(rows_streamed.Load4(rows + 32u));
  const float3x3 to_own = transpose(float3x3(cross(row1.xyz, row2.xyz), cross(row2.xyz, row0.xyz), cross(row0.xyz, row1.xyz)))
                          / dot(row0.xyz, cross(row1.xyz, row2.xyz));
  [loop]
  for (uint corner = lane; corner < count; corner += GROUP) {
    const float3 captured = asfloat(SceneCorner(capture.x + corner).xyz);
    if (any((asuint(captured) & EXPONENT) == EXPONENT)) continue;
    const float3 position = mul(to_own, captured - float3(row0.w, row1.w, row2.w));
    low = min(low, position);
    high = max(high, position);
  }
  lows[lane] = low;
  highs[lane] = high;
  GroupMemoryBarrierWithGroupSync();
  if (lane != 0u || !placed) return;
  [loop]
  for (uint other = 1u; other < GROUP; ++other) {
    low = min(low, lows[other]);
    high = max(high, highs[other]);
  }
  const bool any_corner = low.x <= high.x;
  kept_boxes_written[placement.x * 2u] = any_corner ? float4(low, 1.f) : 0.f;
  kept_boxes_written[placement.x * 2u + 1u] = any_corner ? float4(high, (float)(capture.y / 3u)) : 0.f;
}
