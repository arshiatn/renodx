/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// AMD's screen-space reflections (ssr_amd.hlsli), the denoiser's second pass: each pixel's light with its neighbours' [ffx_denoiser_reflections_prefilter.h].
#include "./ssr_amd_denoise.hlsli"

Texture2D<float> t_depth : register(t2);
Texture2D<float4> t_normal : register(t3);
Texture2D<float4> t_radiance : register(t4);
Texture2D<float> t_variance : register(t5);
Texture2D<float3> t_average : register(t6);  // the last frame's, as the SDK's host binds it (ssr_amd.hpp)
RWTexture2D<float4> t_rw_radiance : register(u0);
RWTexture2D<float> t_rw_variance : register(u1);

float3 LoadRadiance(int3 pixel) { return t_radiance.Load(pixel).rgb; }
float LoadVariance(int3 pixel) { return t_variance.Load(pixel); }
float3 FFX_DENOISER_LoadWorldSpaceNormal(int2 pixel) { return DecodeNormal(t_normal.Load(int3(pixel, 0)).xyz); }
float FFX_DENOISER_LoadDepth(int2 pixel, int mip) { return t_depth.Load(int3(pixel, mip)); }
float3 FFX_DNSR_Reflections_SampleAverageRadiance(float2 uv) { return t_average.SampleLevel(s_linear, uv, 0.f); }

void FFX_DNSR_Reflections_StorePrefilteredReflections(int2 pixel, float3 radiance, float variance)
{
  t_rw_radiance[pixel] = radiance.xyzz;
  t_rw_variance[pixel] = variance;
}

#include "./ffx_dnsr/ffx_denoiser_reflections_prefilter.h"

[numthreads(8, 8, 1)]
void main(int2 pixel : SV_DispatchThreadID, int2 local : SV_GroupThreadID, uint2 group : SV_GroupID)
{
  if (t_tiles.Load(int3(group, 0)) == 0u) return;
  FFX_DNSR_Reflections_Prefilter(pixel, local, RenderSize());
}
