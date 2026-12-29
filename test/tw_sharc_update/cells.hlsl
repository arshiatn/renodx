/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp part 6: the base colours' cells (rt_path.hlsli CacheClaim) that a picture of the whole ball leaves in frame 0: one for the
// middle of every triangle, seen from inside, at the size the camera's distance gives.
#include "./rt_path.hlsli"

cbuffer Cells : register(b1, space7) {
  uint cells_triangles;
  uint cells_colour;  // cache_albedo's word
};

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= cells_triangles) return;
  const float3 a = asfloat(position_pool.Load3(id.x * 36u));
  const float3 b = asfloat(position_pool.Load3(id.x * 36u + 12u));
  const float3 c = asfloat(position_pool.Load3(id.x * 36u + 24u));
  const float3 middle = (a + b + c) / 3.f;
  const float3 face = normalize(cross(b - a, c - a));
  uint entry;
  if (CacheClaim(middle, (dot(face, middle) > 0.f) ? -face : face, entry)) cache_albedo[entry] = uint2(cells_colour, 1u);
}
