/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The reflection pass's sky cube (its t4: R11G11B10F in battle, BC1 on the campaign map), mip 0's six faces as an array
// view in the game's own format, into the helper's R16G16B16A16F faces, which the rays read where they meet nothing (as
// RTXPT Shaders/IntroSample/RTReflections.hlsl:96-101 reads its environment). R11G11B10F fits a half float exactly.
Texture2DArray<float4> faces : register(t0);
RWTexture2DArray<float4> copy : register(u0);
cbuffer constants : register(b0) {
  uint side;  // the cube's; the copy may be larger
};

[numthreads(8, 8, 6)]
void main(uint3 id : SV_DispatchThreadID)
{
  if (any(id.xy >= side)) return;
  copy[id] = float4(max(faces.Load(int4(id, 0)).rgb, 0.f), 1.f);  // max: a NaN becomes 0 (rt_light_copy)
}
