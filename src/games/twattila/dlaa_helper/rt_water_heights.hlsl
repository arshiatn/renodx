/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The lowest and the highest place of the frame's sheets of water (rt_hit_materials.hlsli HitFrame::water_heights, WaterHeight): one dispatch a sheet
// over its corners, all into one pair of words. Build (build.ps1): dxc -T cs_6_5 -Fh rt_water_heights.h -Vn RT_WATER_HEIGHTS.

ByteAddressBuffer corners : register(t18);  // ROOT_POSITIONS: the sheet's, 16 bytes each, xyz its place
RWByteAddressBuffer heights : register(u0, space1);  // ROOT_SCRATCH: the lowest, the highest

cbuffer Dispatch : register(b1) {
  uint corner_count;
};

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= corner_count) return;
  const uint bits = corners.Load(id.x * 16u + 4u);
  const uint word = ((bits >> 31u) != 0u) ? ~bits : (bits | 0x80000000u);  // in the order of the floats
  heights.InterlockedMin(0u, word);
  heights.InterlockedMax(4u, word);
}
