/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Far Water From Waves (water_builds.hpp): the first two moments of a river's normal map with box mips of both, as NVIDIA WaveWorks keeps them for
// its ocean (OceanSurfacePS.hlsl's t1 and t2, ocean_renderer.cpp:1064). The game's own mips are points of level 0, each as steep as it: never
// read here. One dispatch a level.
cbuffer Constants : register(b0) {
  uint2 size;       // the written level's
  uint first_level; // 1: from the game's map, 0: from the level above
  uint padding;
};

Texture2D<float4> normal_map : register(t0);
Texture2D<float2> slopes_above : register(t1);
Texture2D<float3> squares_above : register(t2);
RWTexture2D<float2> slopes : register(u0);   // x, z
RWTexture2D<float4> squares : register(u1);  // x x, z z, x z

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  if (any(pixel >= size)) return;
  if (first_level != 0u) {
    // As the game's water shaders read it: x in alpha, z in green.
    const float2 slope = (normal_map.Load(uint3(pixel, 0u)).ag + 0.001961f) * 2.f - 1.f;
    slopes[pixel] = slope;
    squares[pixel] = float4(slope * slope, slope.x * slope.y, 0.f);
    return;
  }
  uint2 above;
  slopes_above.GetDimensions(above.x, above.y);
  float2 slope = 0.f;
  float3 square = 0.f;
  [unroll]
  for (uint corner = 0u; corner < 4u; ++corner) {
    const uint3 texel = uint3(min(pixel * 2u + uint2(corner & 1u, corner >> 1u), above - 1u), 0u);
    slope += slopes_above.Load(texel);
    square += squares_above.Load(texel);
  }
  slopes[pixel] = slope * 0.25f;
  squares[pixel] = float4(square * 0.25f, 0.f);
}
