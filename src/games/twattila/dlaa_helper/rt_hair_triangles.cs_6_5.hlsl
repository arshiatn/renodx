/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Strands as triangles for a ray structure (R-2955, R-2953), a strand a thread: every straight piece becomes two strips that cross at
// a right angle, four triangles, no corner shared and no index buffer [NV: "disjoint orthogonal triangle strips", RTXCR-Geometry-Library
// CurveTessellation.h; RTXCR samples/pathtracer/shaders/morphTargetAnimation.cs.hlsl]. In our own words.
// A piece without length or without a radius is left out (its direction would be no number), and so is one that `left_out` names.
// Dispatch the strands / 64 groups, rounded up, with `written` at 0; then the first 4 x `written` triangles are the build's.

#include "rt_hair_strands.h"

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
    const float3 along = normalize(end.xyz - start.xyz);
    // Across the axis the piece lies least along [PUB: Stark, "Efficient Construction of Perpendicular Vectors without Branching", 2009].
    const float3 sizes = abs(along);
    const bool x_least = sizes.x < sizes.y && sizes.x < sizes.z;
    const bool y_least = !x_least && sizes.y < sizes.z;
    float3 across[2];
    across[0] = normalize(cross(along, float3(x_least ? 1.f : 0.f, y_least ? 1.f : 0.f, (x_least || y_least) ? 0.f : 1.f)));
    across[1] = cross(along, across[0]);
    [unroll]
    for (uint strip = 0u; strip < 2u; ++strip) {
      const float3 from_start = across[strip] * (start.w * HAIR_STORED_RADIUS);
      const float3 from_end = across[strip] * (end.w * HAIR_STORED_RADIUS);
      const uint first = ((next * HAIR_PIECE_CORNERS) + (strip * 6u)) * 12u;
      // Each triangle begins at the piece's start and ends at its end.
      strips.Store3(first, asuint(start.xyz + from_start));
      strips.Store3(first + 12u, asuint(end.xyz - from_end));
      strips.Store3(first + 24u, asuint(end.xyz + from_end));
      strips.Store3(first + 36u, asuint(start.xyz + from_start));
      strips.Store3(first + 48u, asuint(start.xyz - from_start));
      strips.Store3(first + 60u, asuint(end.xyz - from_end));
    }
    pieces[next++] = (strand * 16u) + piece;
  }
}
