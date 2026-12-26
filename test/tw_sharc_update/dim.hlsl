/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp part 1: a night's light, one voxel given one sample of 0.004061 by each thread of a frame, through the helper's own
// parameters (rt_sharc.hlsli Sharc).
#include "./rt_path.hlsli"

[numthreads(4, 1, 1)]
void main() {
  const SharcParameters sharc = Sharc();
  HashGridKey key;
  HashGridIndex index;
  if (HashGridInsertEntry(sharc.hashGridData, float3(0.1f, 0.1f, 5.f), float3(0.f, 0.f, -1.f), sharc.hashGridParameters, key, index)) {
    SharcAddVoxelData(sharc, index, 0.004061f, 1.f, float3(0.f, 0.f, 1.f), 0.f, 1u);
  }
}
