#ifndef SRC_TWROMEREMASTERED_CAS_HLSLI_
#define SRC_TWROMEREMASTERED_CAS_HLSLI_

// The game's upscaler (below 100% Resolution Scale, Anti-Aliasing on Game's): AMD FidelityFX CAS, CasFilter() of ffx_cas.h
// 1.20190610 with its fast approximations and the green channel's weights, as the game compiled it.
//   Copyright (c) 2017-2019 Advanced Micro Devices, Inc. MIT License: ffx_cas_LICENSE.txt.
// The game runs it on the picture in its gamma and cuts at 1 = UI Brightness: Rendering Mode SDR and Output SDR keep that. The HDR
// modes take AMD's rule (ffx_cas.h, "CAS INPUT REQUIREMENTS" and "HDR10 output via scRGB"): linear Rec.2020, 0 to 1 = 0 to the nits
// where the display clips, and back after the filter.

#include "./shared.h"

Texture2D<float4> InputTexture : register(t0);

cbuffer UpscalerConstants : register(b0) {
  float2 rcpFrame : packoffset(c0);
  float sharpenAmount : packoffset(c0.z);
  uint4 casConst0 : packoffset(c1);  // input over output size, then half of it - 0.5
  uint4 casConst1 : packoffset(c2);  // x: the ring's weight at full sharpening, -1/8 to -1/5
}

// Rendering Mode SDR and Output SDR: the filter as the game runs it, on the picture in its gamma.
bool CasAsGame() {
  return HDR < 0.5f || SI.swap_chain_encoding == 2.f;
}

// What the filter takes as 1: the display's peak (swap_chain_proxy_pixel_shader.ps_5_x.hlsl cuts there), as light in the HDR modes.
float CasPeak() {
  const float3 peak = (((HDR >= 0.5f) ? SI.peak_white_nits : max(SI.diffuse_white_nits, SI.graphics_white_nits)) / SI.graphics_white_nits).xxx;
  return (CasAsGame() ? EncodeFrame(peak) : peak).x;
}

// A texel, w: its green for the weights.
float4 CasLoad(int2 texel, float rcp_peak) {
  float3 color = InputTexture.Load(int3(texel, 0)).rgb;
  if (!CasAsGame()) color = renodx::color::bt2020::from::BT709(DecodeFrame(color));
  color = saturate(color * rcp_peak);
  return float4(color, color.g);
}

float CasRcpLow(float value) {
  return asfloat(0x7EF07EBBu - asuint(value));
}

// The weight of the ring around a texel, from the lowest and the highest green of the five.
float CasRing(float lowest, float highest) {
  const float amount = saturate(min(lowest, 1.f - highest) * CasRcpLow(highest));
  return asfloat(0x1FBC4639u + (asuint(amount) >> 1)) * asfloat(casConst1.x);
}

float4 CasOutput(float3 sum, float weight, float peak) {
  const float rcp_weight = asfloat(0x7EF19FFFu - asuint(weight));
  const float3 color = saturate(sum * (rcp_weight * (-rcp_weight * weight + 2.f))) * peak;
  return float4(CasAsGame() ? color : EncodeFrame(renodx::color::bt709::from::BT2020(color)), 1.f);
}

#endif  // SRC_TWROMEREMASTERED_CAS_HLSLI_
