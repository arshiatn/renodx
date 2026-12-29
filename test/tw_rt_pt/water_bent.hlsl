/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// One unit for water_way.hpp's bent water: the direction in which rt_water_way.hlsli's WaterDraw sends each way of a list, and what the bridge leaves of
// the light that comes to the sheet from there.
#include "../../src/games/twattila/dlaa_helper/rt_rtxdi_pt_bridge.hlsli"

struct Crossing {
  float3 view;    // toward where the ray came from
  float pick;
  float3 normal;  // facing it
  float f0;
  float3 place;   // on the sheet
  float reach;    // to what the ray meets behind it
};
StructuredBuffer<Crossing> crossings : register(t0, space9);
RWStructuredBuffer<float4> picture_rows : register(u204);

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  const uint number = pixel.y * width + pixel.x;
  uint count;
  uint stride;
  crossings.GetDimensions(count, stride);
  if (number >= count || pixel.x >= width) return;
  const Crossing crossing = crossings[number];
  const Water water = WaterFaceOf(1u).water;
  RAB_Surface surface = RAB_EmptySurface();
  surface.position = crossing.place;
  surface.normal = surface.face_normal = crossing.normal;
  surface.view_direction = crossing.view;
  surface.slot = SLOT_SOLID | PT_SLOT_WATER;
  surface.shine_plane = water.loss;
  surface.transmittance = water.loss_way;
  const float3 direction = WaterDraw(crossing.normal, crossing.view, crossing.f0, crossing.pick);
  picture_rows[number * 2u] = float4(direction, 0.f);
  picture_rows[number * 2u + 1u] = float4(PtWaterLeft(surface, direction, crossing.reach), 0.f);
}
