/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Ray Reconstruction's specular hit distance from the screen-space reflections (ssr_hiz.hpp, after the game's reflection
// draw, whose inputs it reads again): what the march mirrored (water, armour, metal) instead of "infinitely far".
// - src: DLSS-RR guide 310.9.16 3.4.9: the world distance from the primary surface to the hit, 65504 for sky. The march
//   starts at the surface moved toward the camera by the game's depth bias (g_depth_bias_intensity x its raw depth), so
//   that shift is taken out of its length: |L d - b z|, d the mirror direction (the game's roughness jitter, at most 5 %,
//   left out: it moves this by up to b x 5 % x sqrt 3).
// - [OURS]: a pixel that blends the hit with the environment cube (the march's confidence, the game's depth fade): the
//   hit's length where the hit has at least half the weight, else 65504. The guide has one distance a pixel and no rule
//   for blends; a mean of the two is no point anything is at.
// - [OURS]: the reduced-size pass (g_buffers_scale below 1): of the 4 nearest of its texels the one nearest in depth, not
//   blended, for the same reason. With g_keep_rays the texels it left to the rays too: nearest to one, the pixel is theirs.
//   A texel's depth is that of the pixel it stands for (reflection_pixel.hlsli).
// - Pixels the pass did not draw: 65504, or with g_keep_rays the ray-traced reflections' own distance, left as it is.
// - All of it by the pixel's roughness guide (RrHitDistance): from 0.25 on 0. Water by its own: the guide still holds the bed's here
//   (the sun light draws', before the water; it is written again at this pass only for rays, rt_core.hpp Reflections). No guide
//   bound: 0, every surface smooth.
// - SSR_NVIDIA (ssr_rr_hits_nvidia.cs, after ssr_nvidia.cs's march, whose length is from the surface and which has no depth fade):
//   its length at a confidence from 1 % on, 65504 for the rest and for what the pass does not draw. With g_keep_rays the water
//   alone (what the rays left to it).
cbuffer camera_VS_PS : register(b0)
{
  float3 camera_position : packoffset(c0);
  float4x4 view : packoffset(c1);
  float4x4 projection : packoffset(c5);
  float4x4 inv_view_projection : packoffset(c21);
  float4 g_viewport_dimensions : packoffset(c29);
}

// The reflection pass's (its b2).
cbuffer parameters : register(b1)
{
  float g_depth_bias_intensity : packoffset(c2);
  float2 g_depth_falloff_range : packoffset(c2.y);
  float g_buffers_scale : packoffset(c5);
}

cbuffer ssr_rr_hits : register(b2)
{
  uint g_keep_rays;
}

Texture2D<float2> t_hit : register(t0);  // the march's length, its confidence (0 a miss, -2 not drawn or the rays')
Texture2D<float> t_depth : register(t1);
#ifndef SSR_NVIDIA
Texture2D<float4> t_normal : register(t2);
#endif
Texture2D<uint4> t_stencil : register(t3);
Texture2D<float> t_roughness : register(t4);  // Ray Reconstruction's guide
Texture2D<float4> t_material : register(t5);  // the material's flags in w
RWTexture2D<float> t_rw_hit_distance : register(u0);

#include "./reflection_pixel.hlsli"
#include "./rr_specular.hlsli"
#include "./ssr_nvidia.hlsli"

static const float SKY_HIT_DISTANCE = 65504.f;  // dlaa_bridge.h RR_SKY_HIT_DISTANCE

float Distance(float depth)
{
  return projection._m32 / (depth - projection._m22);
}

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  if (any(float2(pixel) >= g_viewport_dimensions.xy)) return;
  const float depth = t_depth.Load(int3(pixel, 0));
  float2 hit = float2(0.f, -2.f);
  const bool solid = (t_stencil.Load(int3(pixel, 0)).y & 15u) == 1u;  // the surfaces the pass draws
  const bool water = solid && SsrNvidiaWater(t_material.Load(int3(pixel, 0)).w);
  const float roughness = water ? SSR_NVIDIA_WATER_ROUGHNESS : t_roughness.Load(int3(pixel, 0));
#ifdef SSR_NVIDIA
  const bool drawn = solid;
  if (g_keep_rays != 0u && !water) return;
#else
  static const bool drawn = true;  // the draw's own mark says it
#endif
  [branch]
  if (g_buffers_scale == 1.f)
  {
    if (drawn) hit = t_hit.Load(int3(pixel, 0));
  }
  else if (solid)
  {
    const int2 last = int2(ceil(g_viewport_dimensions.xy * g_buffers_scale)) - 1;
    const int2 first = int2(floor((float2(pixel) + 0.5f) * g_buffers_scale - 0.5f));
    float nearest = 1e30f;
    [unroll]
    for (int index = 0; index < 4; ++index)
    {
      const int2 texel = clamp(first + int2(index & 1, index >> 1), 0, last);
      const float2 candidate = t_hit.Load(int3(texel, 0));
      const float texel_depth = t_depth.Load(int3(ReflectionPixel(uint2(texel), g_buffers_scale, g_viewport_dimensions.xy), 0));
      const float apart = abs(Distance(texel_depth) - Distance(depth));
      if ((candidate.y > -1.5f || g_keep_rays != 0u) && apart < nearest)
      {
        nearest = apart;
        hit = candidate;
      }
    }
  }
#ifdef SSR_NVIDIA
  t_rw_hit_distance[pixel] = RrHitDistance(roughness, (hit.y >= 0.01f) ? min(hit.x, SKY_HIT_DISTANCE) : SKY_HIT_DISTANCE);
#else
  if (hit.y < -1.5f)
  {
    if (g_keep_rays == 0u) t_rw_hit_distance[pixel] = RrHitDistance(roughness, SKY_HIT_DISTANCE);
    return;
  }

  const float depth_fade = saturate((g_depth_falloff_range.y - depth) / (g_depth_falloff_range.y - g_depth_falloff_range.x));
  if (min(hit.y, 1.f - depth_fade) < 0.5f)
  {
    t_rw_hit_distance[pixel] = RrHitDistance(roughness, SKY_HIT_DISTANCE);
    return;
  }
  const float2 uv = (float2(pixel) + 0.5f) * g_viewport_dimensions.zw;
  float4 world = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), depth, 1.f), inv_view_projection);
  world /= world.w;
  const float3 normal = normalize(t_normal.Load(int3(pixel, 0)).xyz * 2.f - 1.f);
  const float forward = dot(reflect(normalize(world.xyz - camera_position), normal), view._m02_m12_m22);
  const float bias = depth * g_depth_bias_intensity;
  t_rw_hit_distance[pixel] =
      RrHitDistance(roughness, min(sqrt(max(hit.x * hit.x - 2.f * hit.x * bias * forward + bias * bias, 0.f)), SKY_HIT_DISTANCE));
#endif
}
