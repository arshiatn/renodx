/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// test/tw_ssr_amd: AMD's own march and denoiser, for the truth of ssr_amd.hpp's: the SDK's ffx_sssr_intersect.h as it came
// (FidelityFX SDK v1.1.4) under what the SSSR 1.3 sample's Common.hlsl gives it, both read from the lab's folder by
// tests.cpp ("amd_intersect.h", "amd_common.hlsl": its binary literals hexadecimal, no Vulkan binding), and the denoiser's
// headers over the sample's own textures. The matrices are AMD's (they stand left of a column), given ready by the test.
// PASS: 0 the march, 1 the reprojection, 2 the prefilter, 3 the temporal pass.
#define FFX_MATRIX_MULTIPLY(m, v) mul(m, v)
#include "../../src/games/twattila/ffx_words.hlsli"

#if PASS == 0
#include "amd_common.hlsl"
#else
#include "amd_constants.hlsl"  // its constants alone: the denoiser's headers bring the functions
#endif

uint2 RenderSize() { return g_buffer_dimensions; }
float2 InverseRenderSize() { return g_inv_buffer_dimensions; }
float4x4 Projection() { return g_proj; }
float4x4 InvProjection() { return g_inv_proj; }
float4x4 InvView() { return g_inv_view; }
float4x4 PrevViewProjection() { return g_prev_view_proj; }
float RoughnessThreshold() { return g_roughness_threshold; }
float TemporalStabilityFactor() { return g_temporal_stability_factor; }

SamplerState s_linear : register(s0);
Texture2D<float> t_roughness : register(t0);

#if PASS == 0

float4x4 ViewMatrix() { return g_view; }
float4x4 InvViewProjection() { return g_inv_view_proj; }
uint MostDetailedMip() { return g_most_detailed_mip; }
uint MinTraversalOccupancy() { return g_min_traversal_occupancy; }
uint MaxTraversalIntersections() { return g_max_traversal_intersections; }
float DepthBufferThickness() { return g_depth_buffer_thickness; }
bool IsMirrorReflection(float roughness) { return FFX_DNSR_Reflections_IsMirrorReflection(roughness); }
float3 ScreenSpaceToViewSpace(float3 position) { return InvProjectPosition(position, g_inv_proj); }

Texture2D<float> t_pyramid : register(t1);
Texture2D<float4> t_normal : register(t2);
Texture2D<float2> t_noise : register(t3);
Texture2D<float4> t_light : register(t4);
TextureCube<float4> t_environment : register(t5);
Texture2D<uint> t_rays : register(t7);
RWTexture2D<float4> t_rw_radiance : register(u0);
RWTexture2D<float2> t_rw_length : register(u1);
static uint2 own_pixel;

// Half size: the light's own pixel of each texel.
#include "../../src/games/twattila/reflection_pixel.hlsli"

float FFX_SSSR_LoadDepth(int2 pixel, int mip) { return t_pyramid.Load(int3(pixel, mip)); }
float3 FFX_SSSR_LoadWorldSpaceNormal(int2 pixel) { return normalize(2.f * t_normal.Load(int3(pixel, 0)).xyz - 1.f); }
float FFX_SSSR_LoadExtractedRoughness(int3 pixel) { return t_roughness.Load(pixel); }
float2 FFX_SSSR_SampleRandomVector2D(uint2 pixel) { return t_noise.Load(int3(pixel % 128u, 0)); }
float3 FFX_SSSR_LoadInputColor(int3 pixel)
{
  uint2 whole;
  t_light.GetDimensions(whole.x, whole.y);
  const bool half_size = g_buffer_dimensions.x * 2u <= whole.x + 1u;
  return t_light.Load(int3(half_size ? ReflectionPixel(pixel.xy, 0.5f, whole) : uint2(pixel.xy), 0)).rgb;
}
float3 FFX_SSSR_SampleEnvironmentMap(float3 direction, float roughness)
{
  // The game's sky (its map from above is black in the test).
  return t_environment.SampleLevel(s_linear, float3(direction.x, max(direction.y, 0.f), direction.z), 0.f).rgb * (1.f - saturate(-direction.y));
}
void FFX_SSSR_StoreRadiance(uint2 pixel, float4 value) { t_rw_radiance[pixel] = value; }
bool IsRayIndexValid(uint index) { return true; }
uint GetRaylist(uint index)
{
  const uint ray = t_rays.Load(int3(own_pixel, 0));
  return PackRayCoords(own_pixel, (ray & 2u) != 0u, (ray & 4u) != 0u, (ray & 8u) != 0u);
}

#include "amd_intersect.h"

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  t_rw_length[pixel] = 0.f;
  own_pixel = pixel;
  if ((t_rays.Load(int3(pixel, 0)) & 1u) != 0u) Intersect(0u, 0u);
}

#else

Texture2D<uint> t_tiles : register(t1);
float FFX_DNSR_Reflections_LoadRoughness(int2 pixel) { return t_roughness.Load(int3(pixel, 0)); }
float3 Decoded(float4 stored) { return normalize(2.f * stored.xyz - 1.f); }

#if PASS == 1

Texture2D<float> t_depth : register(t2);
Texture2D<float4> t_normal : register(t3);
Texture2D<float> t_roughness_history : register(t4);
Texture2D<float> t_depth_history : register(t5);
Texture2D<float4> t_normal_history : register(t6);
Texture2D<float4> t_radiance : register(t7);
Texture2D<float4> t_radiance_history : register(t8);
Texture2D<float> t_variance_history : register(t9);
Texture2D<float> t_samples_history : register(t10);
RWTexture2D<float3> t_rw_reprojected : register(u0);
RWTexture2D<float3> t_rw_average : register(u1);
RWTexture2D<float> t_rw_variance : register(u2);
RWTexture2D<float> t_rw_samples : register(u3);

float FFX_DNSR_Reflections_LoadDepth(int2 pixel) { return t_depth.Load(int3(pixel, 0)); }
float FFX_DNSR_Reflections_LoadDepthHistory(int2 pixel) { return t_depth_history.Load(int3(pixel, 0)); }
float FFX_DNSR_Reflections_SampleDepthHistory(float2 uv) { return t_depth_history.SampleLevel(s_linear, uv, 0.f); }
float3 FFX_DNSR_Reflections_LoadRadiance(int2 pixel) { return t_radiance.Load(int3(pixel, 0)).xyz; }
float FFX_DNSR_Reflections_LoadRayLength(int2 pixel) { return t_radiance.Load(int3(pixel, 0)).w; }
float3 FFX_DNSR_Reflections_LoadRadianceHistory(int2 pixel) { return t_radiance_history.Load(int3(pixel, 0)).xyz; }
float3 FFX_DNSR_Reflections_SampleRadianceHistory(float2 uv) { return t_radiance_history.SampleLevel(s_linear, uv, 0.f).xyz; }
float FFX_DNSR_Reflections_SampleNumSamplesHistory(float2 uv) { return t_samples_history.SampleLevel(s_linear, uv, 0.f); }
float FFX_DNSR_Reflections_SampleVarianceHistory(float2 uv) { return t_variance_history.SampleLevel(s_linear, uv, 0.f); }
float FFX_DNSR_Reflections_SampleRoughnessHistory(float2 uv) { return t_roughness_history.SampleLevel(s_linear, uv, 0.f); }
float3 FFX_DNSR_Reflections_LoadWorldSpaceNormal(int2 pixel) { return Decoded(t_normal.Load(int3(pixel, 0))); }
float3 FFX_DNSR_Reflections_LoadWorldSpaceNormalHistory(int2 pixel) { return Decoded(t_normal_history.Load(int3(pixel, 0))); }
float3 FFX_DNSR_Reflections_SampleWorldSpaceNormalHistory(float2 uv) { return Decoded(t_normal_history.SampleLevel(s_linear, uv, 0.f)); }
void FFX_DNSR_Reflections_StoreRadianceReprojected(int2 pixel, float3 value) { t_rw_reprojected[pixel] = value; }
void FFX_DNSR_Reflections_StoreAverageRadiance(int2 tile, float3 value) { t_rw_average[tile] = value; }
void FFX_DNSR_Reflections_StoreVariance(int2 pixel, float value) { t_rw_variance[pixel] = value; }
void FFX_DNSR_Reflections_StoreNumSamples(int2 pixel, float value) { t_rw_samples[pixel] = value; }
float2 FFX_DNSR_Reflections_LoadMotionVector(int2 pixel);

#include "../../src/games/twattila/ffx_dnsr/ffx_denoiser_reflections_reproject.h"

// The camera's own motion.
float2 FFX_DNSR_Reflections_LoadMotionVector(int2 pixel)
{
  const float2 uv = (float2(pixel) + 0.5f) * g_inv_buffer_dimensions;
  const float3 view_place = FFX_DNSR_Reflections_ScreenSpaceToViewSpace(float3(uv, t_depth.Load(int3(pixel, 0))));
  return FFX_DNSR_Reflections_WorldSpaceToScreenSpacePrevious(FFX_DNSR_Reflections_ViewSpaceToWorldSpace(float4(view_place, 1.f))).xy - uv;
}

#elif PASS == 2

Texture2D<float> t_depth : register(t2);
Texture2D<float4> t_normal : register(t3);
Texture2D<float4> t_radiance : register(t4);
Texture2D<float> t_variance : register(t5);
Texture2D<float3> t_average : register(t6);
RWTexture2D<float4> t_rw_radiance : register(u0);
RWTexture2D<float> t_rw_variance : register(u1);

float3 LoadRadiance(int3 pixel) { return t_radiance.Load(pixel).xyz; }
float LoadVariance(int3 pixel) { return t_variance.Load(pixel); }
float3 FFX_DENOISER_LoadWorldSpaceNormal(int2 pixel) { return Decoded(t_normal.Load(int3(pixel, 0))); }
float FFX_DENOISER_LoadDepth(int2 pixel, int mip) { return t_depth.Load(int3(pixel, mip)); }
float3 FFX_DNSR_Reflections_SampleAverageRadiance(float2 uv) { return t_average.SampleLevel(s_linear, uv, 0.f); }
void FFX_DNSR_Reflections_StorePrefilteredReflections(int2 pixel, float3 radiance, float variance)
{
  t_rw_radiance[pixel] = float4(radiance, 0.f);
  t_rw_variance[pixel] = variance;
}

#include "../../src/games/twattila/ffx_dnsr/ffx_denoiser_reflections_prefilter.h"

#else

Texture2D<float4> t_radiance : register(t2);
Texture2D<float4> t_reprojected : register(t3);
Texture2D<float> t_variance : register(t4);
Texture2D<float> t_samples : register(t5);
Texture2D<float3> t_average : register(t6);
RWTexture2D<float4> t_rw_radiance : register(u0);
RWTexture2D<float> t_rw_variance : register(u1);

float3 FFX_DNSR_Reflections_SampleAverageRadiance(float2 uv) { return t_average.SampleLevel(s_linear, uv, 0.f); }
float3 FFX_DNSR_Reflections_LoadRadiance(int2 pixel) { return t_radiance.Load(int3(pixel, 0)).xyz; }
float3 FFX_DNSR_Reflections_LoadRadianceReprojected(int2 pixel) { return t_reprojected.Load(int3(pixel, 0)).xyz; }
float FFX_DNSR_Reflections_LoadVariance(int2 pixel) { return t_variance.Load(int3(pixel, 0)); }
float FFX_DNSR_Reflections_LoadNumSamples(int2 pixel) { return t_samples.Load(int3(pixel, 0)); }
void FFX_DNSR_Reflections_StoreTemporalAccumulation(int2 pixel, float3 radiance, float variance)
{
  t_rw_radiance[pixel] = float4(radiance, 0.f);
  t_rw_variance[pixel] = variance;
}

#include "../../src/games/twattila/ffx_dnsr/ffx_denoiser_reflections_resolve_temporal.h"

#endif

[numthreads(8, 8, 1)]
void main(int2 pixel : SV_DispatchThreadID, int2 local : SV_GroupThreadID, uint2 group : SV_GroupID)
{
  if (t_tiles.Load(int3(group, 0)) == 0u) return;
#if PASS == 1
  FFX_DNSR_Reflections_Reproject(pixel, local, g_buffer_dimensions, g_temporal_stability_factor, 32);
#elif PASS == 2
  FFX_DNSR_Reflections_Prefilter(pixel, local, g_buffer_dimensions);
#else
  FFX_DNSR_Reflections_ResolveTemporal(pixel, local, g_buffer_dimensions, g_inv_buffer_dimensions, g_temporal_stability_factor);
#endif
}

#endif
