/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// test/tw_ssr_resolve, R-690's B2 (d9_sssr_vs_ffx.md 5.2), lab only (not in twattila\ until B3): AMD's FidelityFX
// reflections denoiser reproject pass (twattila/ffx_dnsr, SDK v1.1.4, MIT, Copyright (C) 2024 Advanced Micro Devices,
// Inc.) over the resolve's filled image (ssr_resolve.cs with g_denoise 0), its callbacks ours (each a marked choice).
// 8 x 8 groups, AMD's 16 x 16 LDS tile. DNSR_MUTANT 1: C-m1 (the disocclusion threshold 0: the history never resets).
#include "./dnsr_shim.hlsli"
#include "../../src/games/twattila/ffx_dnsr/ffx_denoiser_reflections_config.h"
#if DNSR_MUTANT == 1
#undef FFX_DNSR_REFLECTIONS_DISOCCLUSION_THRESHOLD
#define FFX_DNSR_REFLECTIONS_DISOCCLUSION_THRESHOLD 0.0
#endif

Texture2D<float4> t_radiance : register(t0);          // the resolve's filled image (g_denoise 0)
Texture2D<float> t_depth : register(t2);
Texture2D<unorm float4> t_normal : register(t3);      // the world normal x 0.5 + 0.5 (the draw's gbuffer_channel_1)
Texture2D<float4> t_radiance_history : register(t4);  // the last frame's temporal output
Texture2D<float> t_depth_history : register(t5);
Texture2D<unorm float4> t_normal_history : register(t6);
Texture2D<float> t_variance_history : register(t7);
Texture2D<float> t_samples_history : register(t8);
RWTexture2D<float4> u_reprojected : register(u0);
RWTexture2D<float> u_variance : register(u1);
RWTexture2D<float> u_samples : register(u2);
RWTexture2D<float4> u_average : register(u3);         // 1/8 size
RWByteAddressBuffer u_history_log : register(u4);    // per frame: hit / surface / rejected surface choices (water)

float3 Decode(float4 encoded)
{
  return encoded.xyz * 2.f - 1.f;
}

float3 FFX_DNSR_Reflections_LoadRadiance(int2 pixel)
{
  return t_radiance.Load(int3(Clamped(pixel), 0)).rgb;
}

float FFX_DNSR_Reflections_LoadDepth(int2 pixel)
{
  return t_depth.Load(int3(Clamped(pixel), 0));
}

// The camera's motion (Attila has no motion-vector target at the reflection draw): the pixel's point at the last
// frame's camera, minus its uv [OURS, as ssr_resolve.cs reprojects].
float2 FFX_DNSR_Reflections_LoadMotionVector(int2 pixel)
{
  const float2 uv = (float2(pixel) + 0.5f) / g_render_size;
  float4 world = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), FFX_DNSR_Reflections_LoadDepth(pixel), 1.f),
                     g_inv_view_projection);
  world /= world.w;
  const float4 before = mul(float4(world.xyz, 1.f), g_previous_view_projection);
  return before.xy / before.w * float2(0.5f, -0.5f) + 0.5f - uv;
}

// C3 [OURS]: water's geometric normal for the reprojection instead of the wave normal.
float3 FFX_DNSR_Reflections_LoadWorldSpaceNormal(int2 pixel)
{
  if (g_plane_normal != 0.f && t_hit.Load(int3(Clamped(pixel), 0)).y > -1.5f) return float3(0.f, 1.f, 0.f);
  return Decode(t_normal.Load(int3(Clamped(pixel), 0)));
}

// A miss: today's 1000 (ssr_resolve.cs) [OURS: our draw writes 0 for a miss; AMD writes the march end's length].
float FFX_DNSR_Reflections_LoadRayLength(int2 pixel)
{
  const float2 hit = t_hit.Load(int3(Clamped(pixel), 0));
  return (hit.y > 0.f) ? hit.x : 1000.f;
}

float3 FFX_DNSR_Reflections_SampleWorldSpaceNormalHistory(float2 uv)
{
  return Decode(t_normal_history.SampleLevel(s_linear, TextureUv(uv), 0));
}

float3 FFX_DNSR_Reflections_LoadWorldSpaceNormalHistory(int2 pixel)
{
  return Decode(t_normal_history.Load(int3(Clamped(pixel), 0)));
}

float3 FFX_DNSR_Reflections_SampleRadianceHistory(float2 uv)
{
  return t_radiance_history.SampleLevel(s_linear, TextureUv(uv), 0).rgb;
}

float3 FFX_DNSR_Reflections_LoadRadianceHistory(int2 pixel)
{
  return t_radiance_history.Load(int3(Clamped(pixel), 0)).rgb;
}

// [OURS] every frame's water has the same roughness, so the history's is this frame's.
float FFX_DNSR_Reflections_SampleRoughnessHistory(float2 uv)
{
  return (g_gloss_roughness != 0.f) ? 0.09f * (1.f - g_gloss) : 0.f;
}

float FFX_DNSR_Reflections_SampleDepthHistory(float2 uv)
{
  return t_depth_history.SampleLevel(s_linear, TextureUv(uv), 0);
}

float FFX_DNSR_Reflections_LoadDepthHistory(int2 pixel)
{
  return t_depth_history.Load(int3(Clamped(pixel), 0));
}

// No history on the first frame: variance 1, no samples (AMD's own disocclusion values).
float FFX_DNSR_Reflections_SampleVarianceHistory(float2 uv)
{
  return (g_first != 0.f) ? 1.f : t_variance_history.SampleLevel(s_linear, TextureUv(uv), 0);
}

float FFX_DNSR_Reflections_SampleNumSamplesHistory(float2 uv)
{
  return (g_first != 0.f) ? 0.f : t_samples_history.SampleLevel(s_linear, TextureUv(uv), 0);
}

void FFX_DNSR_Reflections_StoreRadianceReprojected(int2 pixel, float3 value)
{
  u_reprojected[pixel] = float4(value, 1.f);
}

void FFX_DNSR_Reflections_StoreVariance(int2 pixel, float value)
{
  u_variance[pixel] = value;
}

// C-m3: the cap 1.
void FFX_DNSR_Reflections_StoreNumSamples(int2 pixel, float value)
{
  u_samples[pixel] = min(value, g_max_samples);
}

void FFX_DNSR_Reflections_StoreAverageRadiance(int2 tile, float3 value)
{
  u_average[tile] = float4(value, 1.f);
}

void LogHistory(int2 pixel, uint kind)
{
  if (all(pixel < int2(g_render_size)) && t_hit.Load(int3(pixel, 0)).y > -1.5f)
  {
    u_history_log.InterlockedAdd(((uint)g_frame * 3u + kind) * 4u, 1u);
  }
}
#define FFX_DNSR_REFLECTIONS_LOG_HISTORY(kind) LogHistory(dispatch_thread_id, kind)
#include "../../src/games/twattila/ffx_dnsr/ffx_denoiser_reflections_reproject.h"

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID, uint2 local : SV_GroupThreadID)
{
  // AMD's sample: 32 samples at most (the mirror branch's own cap is 8, FFX_DNSR_REFLECTIONS_SAMPLES_FOR_ROUGHNESS).
  FFX_DNSR_Reflections_Reproject(int2(pixel), int2(local), RenderSize(), TemporalStabilityFactor(), 32);
}
