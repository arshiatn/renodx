/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// One unit for water_way.hpp: what rt_water_way.hlsli leaves of the light of each way of a list, and the colour that a hit without a material gets
// at the way's end.
#include "../../src/games/twattila/dlaa_helper/rt_rtxdi_pt_bridge.hlsli"

struct Way {
  float3 start;
  float reach;
  float3 direction;
  uint padding;
};
StructuredBuffer<Way> ways : register(t0, space9);
RWStructuredBuffer<float4> picture_rows : register(u204);

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  const uint number = pixel.y * width + pixel.x;
  uint count;
  uint stride;
  ways.GetDimensions(count, stride);
  if (number >= count || pixel.x >= width) return;
  const Way way = ways[number];
  picture_rows[number * 2u] = float4(PathWaterLeft(true, way.start, way.direction, way.reach), way_crossed_water ? 1.f : 0.f);
  picture_rows[number * 2u + 1u] = float4(HitColour(way.start + way.direction * way.reach, float3(0.f, 1.f, 0.f)), 0.f);
}
