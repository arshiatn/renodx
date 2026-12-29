/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Strands as triangles for a ray structure (R-2955, R-2953), a strand a thread: every straight piece becomes two strips that cross at
// a right angle, four triangles, no corner shared and no index buffer (rt_crossed_strips.hlsli).
// A piece without length or without a radius is left out (its direction would be no number), and so is one that `left_out` names.
// Dispatch the strands / 64 groups, rounded up, with `written` at 0; then the first 4 x `written` triangles are the build's.

#include "rt_crossed_strips.hlsli"

StructuredBuffer<float4> points : register(t0);  // rt_hair_points.cs_6_5.hlsl's, of all meshes
StructuredBuffer<uint> left_out : register(t1);  // a word a strand, a bit a piece
RWByteAddressBuffer strips : register(u0);       // R32G32B32_FLOAT, HAIR_PIECE_CORNERS a piece
RWStructuredBuffer<uint> pieces : register(u1);  // of each written piece: its strand x 16 + its number there
RWByteAddressBuffer written : register(u2);      // how many

cbuffer Dispatch : register(b0) {
  uint strands;
};

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint strand = id.x;
  if (strand >= strands) return;
  uint made = ~left_out[strand] & ((1u << HAIR_PIECES) - 1u);
  uint piece;
  for (piece = 0u; piece < HAIR_PIECES; ++piece) {
    const float4 start = points[(strand * HAIR_POINTS) + piece];
    const float4 end = points[(strand * HAIR_POINTS) + piece + 1u];
    if (!(distance(start.xyz, end.xyz) > 1e-6f && min(start.w, end.w) > 0.f)) made &= ~(1u << piece);
  }
  uint next;
  written.InterlockedAdd(0u, countbits(made), next);
  for (piece = 0u; piece < HAIR_PIECES; ++piece) {
    if ((made & (1u << piece)) == 0u) continue;
    const float4 start = points[(strand * HAIR_POINTS) + piece];
    const float4 end = points[(strand * HAIR_POINTS) + piece + 1u];
    float3 corners[HAIR_PIECE_CORNERS];
    CrossedStrips(start, end, corners);
    [unroll]
    for (uint corner = 0u; corner < HAIR_PIECE_CORNERS; ++corner) {
      strips.Store3(((next * HAIR_PIECE_CORNERS) + corner) * 12u, asuint(corners[corner]));
    }
    pieces[next++] = (strand * 16u) + piece;
  }
}
