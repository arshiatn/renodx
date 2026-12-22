/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Frame generation's frames from an scRGB swap chain that shows SDR (output_encoding.hpp's Follow: Windows HDR went off
// while the game runs): the SDR signal again, which swap_chain_proxy.hlsli sent as linear light.
#include "../../shaders/color/srgb.hlsl"

Texture2D t0 : register(t0);

float4 main(float4 vpos : SV_POSITION, float2 uv : TEXCOORD0) : SV_TARGET {
  return float4(renodx::color::srgb::Encode(saturate(t0.Load(int3(vpos.xy, 0)).rgb)), 1.f);
}
