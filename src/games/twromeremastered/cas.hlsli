#ifndef SRC_TWROMEREMASTERED_CAS_HLSLI_
#define SRC_TWROMEREMASTERED_CAS_HLSLI_

// The game's upscaler (below 100% Resolution Scale, Anti-Aliasing on Game's): AMD FidelityFX CAS, CasFilter() of ffx_cas.h
// 1.20190610 with its fast approximations and the green channel's weights, as the game compiled it.
//   Copyright (c) 2017-2019 Advanced Micro Devices, Inc. MIT License (the credits on the add-on's About page).
// The game cuts the picture at 1 = UI Brightness. Here the display's peak is 1 inside the filter, AMD's rule for HDR (ffx_cas.h,
// "SUGGESTIONS FOR INTEGRATION" and "INPUT FORMAT SPECIFIC CASES": 0 to 1 is 0 to the nits where the display clips), and no cut
// in the HDR modes: the frame holds wide-gamut colors as negative BT.709 numbers. AMD wants Rec.2020 there, where nothing is
// negative: the sums of the colors come out the same in both, the weights take their green from 0 to 1 as AMD's input must be.
// The game's own departure from AMD stays: it filters the picture in its gamma, AMD asks for linear light.

#include "./shared.h"

Texture2D<float4> InputTexture : register(t0);

cbuffer UpscalerConstants : register(b0) {
  float2 rcpFrame : packoffset(c0);
  float sharpenAmount : packoffset(c0.z);
  uint4 casConst0 : packoffset(c1);  // input over output size, then half of it - 0.5
  uint4 casConst1 : packoffset(c2);  // x: the ring's weight at full sharpening, -1/8 to -1/5
}

// The display's peak in the frame (swap_chain_proxy_pixel_shader.ps_5_x.hlsl cuts there), in the frame's gamma.
float CasPeak() {
  return EncodeFrame((((HDR >= 0.5f) ? SI.peak_white_nits : max(SI.diffuse_white_nits, SI.graphics_white_nits))
                      / SI.graphics_white_nits).xxx).x;
}

// A texel, w: its green for the weights, which AMD's sums take from 0 to 1 only.
float4 CasLoad(int2 texel, float rcp_peak) {
  const float3 color = InputTexture.Load(int3(texel, 0)).rgb * rcp_peak;
  return float4(color, saturate(color.g));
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
  float3 color = sum * (rcp_weight * (-rcp_weight * weight + 2.f));
  if (HDR < 0.5f || SI.swap_chain_encoding == 2.f) color = saturate(color);  // Rendering Mode SDR and Output SDR: as the game
  return float4(color * peak, 1.f);
}

#endif  // SRC_TWROMEREMASTERED_CAS_HLSLI_
