/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Far Water From Waves (water_builds.hpp): the lobe taken out where the river is not what the pixel shows. A hull or a man drawn over it later
// has no water flag; a sea or a lake drawn over the river's end has it too, but reflects .02 where a river reflects .15.
Texture2D<float4> gbuffer_colour : register(t0);
Texture2D<float4> gbuffer_material : register(t1);
RWTexture2D<uint2> water_lobe : register(u0);

static const uint WATER_FLAG = 4u;
static const float RIVER_REFLECTANCE = 0.125f;  // aa_rr_guides.cs_5_0.hlsl's

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  const uint3 place = uint3(pixel, 0u);
  if ((uint(gbuffer_material.Load(place).a * 255.f + 0.5f) & WATER_FLAG) == 0u || gbuffer_colour.Load(place).a <= RIVER_REFLECTANCE) {
    water_lobe[pixel] = 0u;
  }
}
