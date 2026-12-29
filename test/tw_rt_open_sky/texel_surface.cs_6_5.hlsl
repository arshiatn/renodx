/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp part 20: the surface a bounce texel shows (dlaa_helper/rt_path.hlsli TexelSurface), its normal and its rays' origin.
#include "../../src/games/twattila/dlaa_helper/rt_path.hlsli"

RWTexture2D<float4> texel_normal : register(u0, space9);
RWTexture2D<float4> texel_origin : register(u1, space9);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  float3 normal;
  float3 origin;
  DrawnFace face;
  const float4 position = TexelSurface(id.xy, normal, origin, face);
  texel_normal[id.xy] = float4(normal, position.w);
  texel_origin[id.xy] = float4(origin, 1.f);
}
