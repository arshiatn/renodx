/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// test/tw_ssr_resolve, R-690's B2 / G3 arm C: what AMD's FidelityFX SDK v1.1.4 denoiser headers
// (src/games/twattila/ffx_dnsr, MIT, Copyright (C) 2024 Advanced Micro Devices, Inc.; its ClipAABB from Playdead's
// "Temporal Reprojection Anti-Aliasing", MIT, (c) 2015 Playdead) take from ffx_core, for fxc cs_5_0 and their float
// path only [OURS: these shims; ffx_core itself is not vendored], and what both lab passes read. Credit: "Reflections'
// denoiser: AMD FidelityFX Denoiser, Copyright (C) 2024 Advanced Micro Devices, MIT License."
#ifndef TEST_TW_SSR_RESOLVE_DNSR_SHIM_HLSLI_
#define TEST_TW_SSR_RESOLVE_DNSR_SHIM_HLSLI_

#define FFX_HLSL 1
#define FFX_HALF 0
typedef bool FfxBoolean;
typedef float FfxFloat32;
typedef float2 FfxFloat32x2;
typedef float3 FfxFloat32x3;
typedef float4 FfxFloat32x4;
typedef float4x4 FfxFloat32Mat4;
typedef int FfxInt32;
typedef int2 FfxInt32x2;
typedef uint FfxUInt32;
typedef uint2 FfxUInt32x2;
#define FFX_GROUPSHARED groupshared
#define FFX_GROUP_MEMORY_BARRIER GroupMemoryBarrierWithGroupSync()
#define FFX_SELECT(c, a, b) ((c) ? (a) : (b))
// AMD multiplies column vectors (matrix x vector); the game's matrices (and G3's) take row vectors.
#define FFX_MATRIX_MULTIPLY(m, v) mul(v, m)
#define ffxLerp(a, b, t) lerp(a, b, t)
#define ffxFract(x) frac(x)
#define ffxF32ToF16(v) f32tof16(v)
// Only the headers' own entry wrappers (Reproject, ResolveTemporal) use these; the lab passes call
// FFX_DNSR_Reflections_Reproject / _ResolveTemporal with plain 8 x 8 groups.
#define ffxRemapForWaveReduction(index) uint2((index) % 8u, (index) / 8u)
#define GetDenoiserTile(group) 0u

// The test's (tests.cpp DnsrConstants): the game's camera as G3 builds it, row-vector matrices.
cbuffer dnsr : register(b0)
{
  float4x4 g_inv_projection;
  float4x4 g_inv_view;
  float4x4 g_previous_view_projection;
  float4x4 g_inv_view_projection;  // this frame's (the camera's motion vector)
  float2 g_render_size;            // the view's (top-left of the textures)
  float2 g_texture_inverse_size;   // 1 / the textures' size
  float g_history_clip;            // the temporal pass's history_clip_weight (AMD's sample: 0.7; mutant C-m2: 1e6)
  float g_gloss_roughness;         // 0: roughness 0 for water (AMD's mirror branch); 1: 0.09 (1 - gloss) (arm C2)
  float g_plane_normal;            // 1: water's geometric normal (0, 1, 0) instead of the wave normal (arm C3)
  float g_max_samples;             // the stored sample count's cap (mutant C-m3: 1; else 1e9)
  float g_gloss;
  float g_frame;
  float g_first;                   // 1: no history (the first frame)
  float g_identity;                // 1: control C-id (sample count 1, average = the pixel's own radiance)
}

float2 InverseRenderSize()
{
  return 1.f / g_render_size;
}

uint2 RenderSize()
{
  return uint2(g_render_size);
}

float TemporalStabilityFactor()
{
  return g_history_clip;
}

float4x4 InvProjection()
{
  return g_inv_projection;
}

float4x4 InvView()
{
  return g_inv_view;
}

float4x4 PrevViewProjection()
{
  return g_previous_view_projection;
}

// [OFFICIAL: FidelityFX SDK v1.1.4 samples/sssr/sssrrendermodule.h:76, m_RoughnessThreshold = 0.2f, the SSSR
// sample's default] water and the game's mirror pixels are far below it.
float RoughnessThreshold()
{
  return 0.2f;
}

SamplerState s_linear : register(s0);
Texture2D<float2> t_hit : register(t1);  // ssr_hiz's: -2 not drawn (non-glossy here: passed through)

int2 Clamped(int2 pixel)
{
  return clamp(pixel, 0, int2(g_render_size) - 1);
}

// A view uv's texel in the screen-size textures (the view in their top-left).
float2 TextureUv(float2 uv)
{
  return uv * g_render_size * g_texture_inverse_size;
}

float FFX_DNSR_Reflections_LoadRoughness(int2 pixel)
{
  if (t_hit.Load(int3(Clamped(pixel), 0)).y < -1.5f) return 1.f;
  return (g_gloss_roughness != 0.f) ? 0.09f * (1.f - g_gloss) : 0.f;
}

#endif  // TEST_TW_SSR_RESOLVE_DNSR_SHIM_HLSLI_
