/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The corners of each record's first triangle, as every hit reads them (tests.cpp CornerBits).
#include "rt_scene.hlsli"

RWStructuredBuffer<uint> corners_read : register(u200);

[numthreads(1, 1, 1)]
void main(uint record : SV_DispatchThreadID) {
  float3 corners[3];
  TriangleCorners(record, 0u, corners[0], corners[1], corners[2]);
  [unroll]
  for (uint corner = 0u; corner < 3u; ++corner) {
    [unroll]
    for (uint axis = 0u; axis < 3u; ++axis) corners_read[(record * 3u + corner) * 3u + axis] = asuint(corners[corner][axis]);
  }
}
