/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's Water Caustics (addon.cpp): the light rippling on river and lake beds, a tile of the world (WATER_CAUSTICS_TILE
// metres a side, its texture repeated) the patched water shaders read at t51 by their world position (the refracted
// bed's colour x (1 + this)): water_caustics.hlsli's pattern times the strength.
#include "./water_caustics.hlsli"

RWTexture2D<float> caustics : register(u0);

cbuffer water_caustics : register(b0)
{
  float time;      // seconds
  float strength;  // Water Caustics
  float2 padding;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  uint2 size;
  caustics.GetDimensions(size.x, size.y);
  if (any(id.xy >= size)) return;
  const float2 uv = (float2(id.xy) + 0.5f) / float2(size);
  caustics[id.xy] = WaterCausticsAt(uv, time) * strength;
}
