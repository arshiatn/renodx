/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// test/tw_ssr_resolve, R-690's B2 (d9_sssr_vs_ffx.md 5.2), lab only (not in twattila\ until B3): AMD's FidelityFX
// reflections denoiser temporal resolve (twattila/ffx_dnsr, SDK v1.1.4, MIT, Copyright (C) 2024 Advanced Micro
// Devices, Inc.) after ssr_dnsr_reproject.cs, its callbacks ours. No prefilter: the mirror branch (roughness 0) has
// none in AMD's pipeline either [OURS for arm C2's roughness, which AMD would prefilter]. Pixels the draw left
// (t1.y -2: roughness 1) pass through.
#include "./dnsr_shim.hlsli"

Texture2D<float4> t_radiance : register(t0);     // the resolve's filled image (g_denoise 0)
Texture2D<float4> t_reprojected : register(t3);  // ssr_dnsr_reproject.cs's
Texture2D<float> t_variance : register(t4);
Texture2D<float> t_samples : register(t5);
Texture2D<float4> t_average : register(t6);      // 1/8 size
RWTexture2D<float4> u_result : register(u0);     // the reflection (and next frame's radiance history)
RWTexture2D<float> u_variance : register(u1);    // next frame's variance history

float3 FFX_DNSR_Reflections_LoadRadiance(int2 pixel)
{
  return t_radiance.Load(int3(Clamped(pixel), 0)).rgb;
}

float3 FFX_DNSR_Reflections_LoadRadianceReprojected(int2 pixel)
{
  return t_reprojected.Load(int3(Clamped(pixel), 0)).rgb;
}

float FFX_DNSR_Reflections_LoadVariance(int2 pixel)
{
  return t_variance.Load(int3(Clamped(pixel), 0));
}

// C-id: 1 (the history's weight 0).
float FFX_DNSR_Reflections_LoadNumSamples(int2 pixel)
{
  if (g_identity != 0.f) return 1.f;
  return t_samples.Load(int3(Clamped(pixel), 0));
}

// uv8 is the pixel over AMD's FFX_DNSR_Reflections_RoundUp8 of the view's size (declared after this callback, so its
// rule repeated here); x that size = the pixel; the 1/8 texture holds the view's tiles in its top-left.
float3 FFX_DNSR_Reflections_SampleAverageRadiance(float2 uv8)
{
  const uint2 size = RenderSize();
  const uint2 rounded = ((size & ~7u) == size) ? size : size + 8u;
  // C-id: the pixel's own radiance (the average's lerp an identity).
  if (g_identity != 0.f) return FFX_DNSR_Reflections_LoadRadiance(int2(uv8 * float2(rounded)));
  return t_average.SampleLevel(s_linear, uv8 * float2(rounded) * g_texture_inverse_size, 0).rgb;
}

void FFX_DNSR_Reflections_StoreTemporalAccumulation(int2 pixel, float3 radiance, float variance)
{
  u_result[pixel] = float4(radiance, 1.f);
  u_variance[pixel] = variance;
}
#include "../../src/games/twattila/ffx_dnsr/ffx_denoiser_reflections_resolve_temporal.h"

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID, uint2 local : SV_GroupThreadID)
{
  FFX_DNSR_Reflections_ResolveTemporal(int2(pixel), int2(local), RenderSize(), InverseRenderSize(),
                                       TemporalStabilityFactor());
}
