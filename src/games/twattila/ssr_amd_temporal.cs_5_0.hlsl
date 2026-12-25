/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// AMD's screen-space reflections (ssr_amd.hlsli), the denoiser's last pass: the light with last frame's, kept inside what its
// neighbours show [ffx_denoiser_reflections_resolve_temporal.h]. Its result is the picture and next frame's history; w, which
// AMD leaves free: 1 where the method reflects, 0 where the game's environment stays (rough surfaces, the sky).
#include "./ssr_amd_denoise.hlsli"

Texture2D<float4> t_radiance : register(t2);
Texture2D<float4> t_reprojected : register(t3);
Texture2D<float> t_variance : register(t4);
Texture2D<float> t_samples : register(t5);   // the last frame's, and
Texture2D<float3> t_average : register(t6);  // so this one, as the SDK's host binds them (ssr_amd.hpp)
RWTexture2D<float4> t_rw_radiance : register(u0);
RWTexture2D<float> t_rw_variance : register(u1);

float3 FFX_DNSR_Reflections_SampleAverageRadiance(float2 uv) { return t_average.SampleLevel(s_linear, uv, 0.f); }
float3 FFX_DNSR_Reflections_LoadRadiance(int2 pixel) { return t_radiance.Load(int3(pixel, 0)).rgb; }
float3 FFX_DNSR_Reflections_LoadRadianceReprojected(int2 pixel) { return t_reprojected.Load(int3(pixel, 0)).rgb; }
float FFX_DNSR_Reflections_LoadVariance(int2 pixel) { return t_variance.Load(int3(pixel, 0)); }
float FFX_DNSR_Reflections_LoadNumSamples(int2 pixel) { return t_samples.Load(int3(pixel, 0)); }

void FFX_DNSR_Reflections_StoreTemporalAccumulation(int2 pixel, float3 radiance, float variance)
{
  t_rw_radiance[pixel] = float4(radiance, (FFX_DNSR_Reflections_LoadRoughness(pixel) < RoughnessThreshold()) ? 1.f : 0.f);
  t_rw_variance[pixel] = variance;
}

#include "./ffx_dnsr/ffx_denoiser_reflections_resolve_temporal.h"

[numthreads(8, 8, 1)]
void main(int2 pixel : SV_DispatchThreadID, int2 local : SV_GroupThreadID, uint2 group : SV_GroupID)
{
  if (t_tiles.Load(int3(group, 0)) == 0u) return;
  FFX_DNSR_Reflections_ResolveTemporal(pixel, local, RenderSize(), InverseRenderSize(), TemporalStabilityFactor());
}
