/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The game's 0xD95D172B, the same pass on Intel's cards (Alpha Blend 2): two layers a pixel, sorted already. As see_through_lay.ps_5_0.hlsl.
#include "./see_through_lay.hlsli"

StructuredBuffer<uint4> layers : register(t0);  // the nearer's light and what it lets through, the farther's and what both let through
Texture2D<uint> pixel_state : register(t1);  // bit 0: no layer there

float4 main(float4 position : SV_Position) : SV_Target
{
  const uint2 pixel = uint2(position.xy);
  if ((pixel_state.Load(int3(pixel, 0)) & 1u) != 0u) return 0.f;
  float4 laid;
  if (RaysAnswer(pixel, laid)) return laid;
  const uint4 both = layers[uint(float(pixel.y) * floor(g_screen_size.x) + float(pixel.x))];
  const float3 light = float(both.y & 255u) * (1.f / 255.f) * GameLight(both.z) + GameLight(both.x);
  return float4(light, -float(both.w & 255u) * (1.f / 255.f) + 1.f);
}
