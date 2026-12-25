/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// AMD's screen-space reflections (ssr_amd.hlsli), the denoiser's first pass: last frame's light found again where the surface
// was, or where the reflected point was, and the mean light of 8 x 8 pixels [ffx_denoiser_reflections_reproject.h].
#include "./ssr_amd_denoise.hlsli"
#include "./reflection_pixel.hlsli"

Texture2D<float> t_depth : register(t2);
Texture2D<float4> t_normal : register(t3);
Texture2D<float> t_roughness_history : register(t4);
Texture2D<float> t_depth_history : register(t5);
Texture2D<float4> t_normal_history : register(t6);
Texture2D<float4> t_radiance : register(t7);  // this frame's rays, their length in w
Texture2D<float4> t_radiance_history : register(t8);
Texture2D<float> t_variance_history : register(t9);
Texture2D<float> t_samples_history : register(t10);
Texture2D<float2> t_motion : register(t11);   // to where a pixel of the scene was last frame, in its pixels (anti_aliasing.hpp)
RWTexture2D<float4> t_rw_reprojected : register(u0);
RWTexture2D<float3> t_rw_average : register(u1);
RWTexture2D<float> t_rw_variance : register(u2);
RWTexture2D<float> t_rw_samples : register(u3);

float FFX_DNSR_Reflections_LoadDepth(int2 pixel) { return t_depth.Load(int3(pixel, 0)); }
float FFX_DNSR_Reflections_LoadDepthHistory(int2 pixel) { return t_depth_history.Load(int3(pixel, 0)); }
float FFX_DNSR_Reflections_SampleDepthHistory(float2 uv) { return t_depth_history.SampleLevel(s_linear, uv, 0.f); }
float3 FFX_DNSR_Reflections_LoadRadiance(int2 pixel) { return t_radiance.Load(int3(pixel, 0)).rgb; }
float FFX_DNSR_Reflections_LoadRayLength(int2 pixel) { return t_radiance.Load(int3(pixel, 0)).w; }
float3 FFX_DNSR_Reflections_LoadRadianceHistory(int2 pixel) { return t_radiance_history.Load(int3(pixel, 0)).rgb; }
float3 FFX_DNSR_Reflections_SampleRadianceHistory(float2 uv) { return t_radiance_history.SampleLevel(s_linear, uv, 0.f).rgb; }
float FFX_DNSR_Reflections_SampleNumSamplesHistory(float2 uv) { return t_samples_history.SampleLevel(s_linear, uv, 0.f); }
float FFX_DNSR_Reflections_SampleVarianceHistory(float2 uv) { return t_variance_history.SampleLevel(s_linear, uv, 0.f); }
float FFX_DNSR_Reflections_SampleRoughnessHistory(float2 uv) { return t_roughness_history.SampleLevel(s_linear, uv, 0.f); }
float3 FFX_DNSR_Reflections_LoadWorldSpaceNormal(int2 pixel) { return DecodeNormal(t_normal.Load(int3(pixel, 0)).xyz); }
float3 FFX_DNSR_Reflections_LoadWorldSpaceNormalHistory(int2 pixel) { return DecodeNormal(t_normal_history.Load(int3(pixel, 0)).xyz); }
float3 FFX_DNSR_Reflections_SampleWorldSpaceNormalHistory(float2 uv) { return DecodeNormal(t_normal_history.SampleLevel(s_linear, uv, 0.f).xyz); }
void FFX_DNSR_Reflections_StoreRadianceReprojected(int2 pixel, float3 value) { t_rw_reprojected[pixel] = float4(value, 0.f); }
void FFX_DNSR_Reflections_StoreAverageRadiance(int2 tile, float3 value) { t_rw_average[tile] = value; }
void FFX_DNSR_Reflections_StoreVariance(int2 pixel, float value) { t_rw_variance[pixel] = value; }
void FFX_DNSR_Reflections_StoreNumSamples(int2 pixel, float value) { t_rw_samples[pixel] = value; }

float2 FFX_DNSR_Reflections_LoadMotionVector(int2 pixel);

#include "./ffx_dnsr/ffx_denoiser_reflections_reproject.h"

// The game has no motion vectors: the ones the add-on makes for the upscaler, or without one the camera's alone.
float2 FFX_DNSR_Reflections_LoadMotionVector(int2 pixel)
{
  if (g_has_motion != 0u) return t_motion.Load(int3(ReflectionPixel(pixel, g_buffers_scale, g_view_size), 0)) / g_view_size;
  const float2 uv = (float2(pixel) + 0.5f) * InverseRenderSize();
  const float3 view_place = FFX_DNSR_Reflections_ScreenSpaceToViewSpace(float3(uv, FFX_DNSR_Reflections_LoadDepth(pixel)));
  return FFX_DNSR_Reflections_WorldSpaceToScreenSpacePrevious(FFX_DNSR_Reflections_ViewSpaceToWorldSpace(float4(view_place, 1.f))).xy - uv;
}

[numthreads(8, 8, 1)]
void main(int2 pixel : SV_DispatchThreadID, int2 local : SV_GroupThreadID, uint2 group : SV_GroupID)
{
  if (t_tiles.Load(int3(group, 0)) == 0u) return;
  // At most 32 frames [the header's own entry point].
  FFX_DNSR_Reflections_Reproject(pixel, local, RenderSize(), TemporalStabilityFactor(), 32);
}
