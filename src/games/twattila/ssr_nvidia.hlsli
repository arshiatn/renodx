/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's screen-space reflections in Attila (ssr_nvidia.hpp, R-2815), after the method of her RTXPT's intro sample (1.9.0,
// Rtxpt/Shaders/IntroSample/SSRPasses.hlsl:343-667, DeferredLightingCombine.hlsl:82-91): one ray a pixel over a depth
// pyramid (ssr_nvidia.cs), its light and confidence in a chain of blurs (ssr_nvidia_blur.cs), of which the roughness picks
// the level (SsrNvidiaChain, in the game's second blur). No history, no denoiser.
#ifndef SRC_GAMES_TWATTILA_SSR_NVIDIA_HLSLI_
#define SRC_GAMES_TWATTILA_SSR_NVIDIA_HLSLI_

#include "./material_shine.hlsli"
#include "./rr_specular.hlsli"

// Whether the G-buffer's third target (`material`: its w) marks water.
bool SsrNvidiaWater(float material) {
  return ((uint)floor(material * 255.f + 0.5f) & 4u) != 0u;
}

// Water's gloss is no roughness: the game writes one constant on all of it. Its roughness: what Ray Reconstruction's guide
// gives it (aa_rr_guides.cs).
static const float SSR_NVIDIA_WATER_ROUGHNESS = 0.0300061f;

// A surface's roughness from its gloss.
float SsrNvidiaRoughness(float gloss, float material) {
  return SsrNvidiaWater(material) ? SSR_NVIDIA_WATER_ROUGHNESS : GlossRoughness(gloss);
}

// The chain (ssr_nvidia.hpp binds it at the game's second blur): light, and its confidence in a.
Texture2D<float4> t_ssr_chain : register(t49);
SamplerState s_ssr_chain : register(s8);  // linear, between the levels too, clamped
// The filtered sky (sky_filter.hlsli), bound there and at the reflection pass, with that sampler.
TextureCube<float4> t_filtered_sky : register(t52);
// The strength's a and b (shine_table.cs), bound at the second blur.
Texture2D<float2> t_shine_table : register(t54);

// NVIDIA's strength of a reflection the screen or the filtered sky gives (Shine on Rough Surfaces), in place of the game's factor x its
// specular colour. `f0`: the reflectance x that colour; `n_dot_v`: the normal and the way to whoever looks.
float3 SsrNvidiaShine(Texture2D<float2> table, SamplerState linear_clamp, float3 f0, float n_dot_v, float roughness) {
  return MaterialShineOfFiltered(f0, table.SampleLevel(linear_clamp, float2(saturate(n_dot_v), roughness), 0.f));
}

// The chain's light at `uv` of the view, blurred as wide as `roughness` asks: level roughness x `last_level`, the full-size
// view's last one [NV: DeferredLightingCombine.hlsl:86, IntroSample.cpp:1166]. `half_size`: the chain begins at half size, so
// its levels are one lower.
float4 SsrNvidiaChain(float2 uv, float roughness, uint last_level, bool half_size) {
  return t_ssr_chain.SampleLevel(s_ssr_chain, uv, max(roughness * last_level - (half_size ? 1.f : 0.f), 0.f));
}

// The same for AMD's picture (ssr_amd.hpp, `last_level` 0) where a texel is 2 x 2 of the view's pixels: of the four texels around
// `place` (SV_Position), as near as each is, those its method lit. It has none for a surface rougher than its threshold.
float4 SsrAmdHalfSize(float2 place, float roughness) {
  if (roughness * roughness >= 0.2f) return 0.f;  // ssr_amd.hlsli RoughnessThreshold
  float2 size;
  t_ssr_chain.GetDimensions(size.x, size.y);
  const float2 texels = place * 0.5f - 0.5f;
  const float2 part = frac(texels);
  const float4 nearness = float4((1.f - part.x) * (1.f - part.y), part.x * (1.f - part.y), (1.f - part.x) * part.y, part.x * part.y);
  float4 sum = 0.f;
  for (int index = 0; index < 4; ++index) {
    const float4 texel = t_ssr_chain.Load(int3(clamp(int2(floor(texels)) + int2(index & 1, index >> 1), 0, int2(size) - 1), 0));
    sum += float4(texel.rgb, 1.f) * (texel.a * nearness[index]);
  }
  return (sum.a > 0.f) ? float4(sum.rgb / sum.a, 1.f) : 0.f;
}

#endif  // SRC_GAMES_TWATTILA_SSR_NVIDIA_HLSLI_
