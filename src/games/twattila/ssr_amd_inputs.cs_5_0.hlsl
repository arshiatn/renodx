/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// AMD's screen-space reflections (ssr_amd.hlsli), first: the frame as AMD's passes read it, at the reflections' own size (at
// the game's half size each texel its one full-size pixel, reflection_pixel.hlsli). The depth turned round (the first level of
// the pyramid), the world normal x 0.5 + 0.5, and the roughness as AMD keeps it: squared, the lobe's alpha, in 8 bits [ffx_sssr.cpp
// R8_UNORM; ffx_sssr_callbacks_hlsl.h LoadRoughnessFromMaterialParametersInput]. Water's is ssr_nvidia.hlsli's 0.03, whose
// square those bits hold as 0: a mirror to AMD. The sky: depth 0, roughness 1, no reflection.
#include "./ssr_amd.hlsli"
#include "./reflection_pixel.hlsli"
#include "./ssr_nvidia.hlsli"

Texture2D<float4> t_normal : register(t0);    // the world normal x 0.5 + 0.5, the gloss
Texture2D<float4> t_material : register(t1);  // the material's flags in w
Texture2D<float> t_depth : register(t2);
RWTexture2D<float> t_rw_depth : register(u0);
RWTexture2D<unorm float4> t_rw_normal : register(u1);
RWTexture2D<unorm float> t_rw_roughness : register(u2);

[numthreads(8, 8, 1)]
void main(uint2 texel : SV_DispatchThreadID)
{
  if (any(texel >= g_size)) return;
  const int3 pixel = int3(ReflectionPixel(texel, g_buffers_scale, g_view_size), 0);
  const float depth = t_depth.Load(pixel);
  const float4 normal_gloss = t_normal.Load(pixel);
  const float roughness = SsrNvidiaRoughness(normal_gloss.w, t_material.Load(pixel).w);
  t_rw_depth[texel] = 1.f - depth;
  t_rw_normal[texel] = float4(normal_gloss.xyz, 0.f);
  t_rw_roughness[texel] = (depth < 1.f) ? (roughness * roughness) : 1.f;
}
