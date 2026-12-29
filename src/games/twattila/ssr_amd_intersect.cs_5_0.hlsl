/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// AMD's screen-space reflections (ssr_amd.hlsli): the rays [ffx_sssr_intersect.h Intersect]. What the light is read from is the
// game's lit picture; a ray without a hit has the game's environment along itself. u0: the light and the ray's length for the
// denoiser, or, without it, the light and 1 (the picture). u1, under Ray Reconstruction (ssr_rr_hits_nvidia.cs): the ray's length
// in the game's units, and the hit's confidence: -2 where no ray goes (ssr_rr_hits.cs: its distance is by the roughness).
Texture2D<float2> t_noise : register(t3);
Texture2D<float4> t_light : register(t4);
Texture2D<uint> t_rays : register(t7);  // ssr_amd_classify.cs
RWTexture2D<float2> t_rw_length : register(u1);

#define FFX_SSSR_STORE_HIT(coords, length, confidence) t_rw_length[coords] = float2((length) * g_units_per_metre, confidence)
// 1 % of the ray's length on top: AMD's "add thickness with distance" [FidelityFX SDK 1.1.4 samples/hybridreflections,
// Intersect.hlsl:359-363, hybridreflectionsrendermodule.h:208].
#define FFX_SSSR_THICKNESS(ray) (g_thickness + 0.01f * length(ray))
#include "./ssr_amd_scene.hlsli"
#include "./ssr_haze.hlsli"

float FFX_SSSR_LoadExtractedRoughness(int3 pixel) { return t_roughness.Load(pixel); }
float2 FFX_SSSR_SampleRandomVector2D(uint2 pixel) { return t_noise.Load(int3(pixel % 128u, 0)); }

// AMD asks for it at a hit alone, and mixes the environment in by the hit's confidence afterwards: the haze's place. A pixel of the
// sky (AMD looks for it one level up, in 2 x 2) is a miss: no haze (ssr_haze.hlsli). max: a not-a-number of the game's to 0, which
// the denoiser would spread.
float3 FFX_SSSR_LoadInputColor(int3 pixel)
{
  const float3 light = max(t_light.Load(int3(ReflectionPixel(pixel.xy, g_buffers_scale, g_view_size), 0)).rgb, 0.f);
  [branch]
  if (t_pyramid.Load(int3(pixel.xy, 0)) <= 0.f) return light;
  return ThroughHaze(light, own_place, PlaceAt(pixel.xy));
}

void FFX_SSSR_StoreRadiance(uint2 pixel, float4 value) { t_rw_radiance[pixel] = float4(value.rgb, (g_denoise != 0u) ? value.w : 1.f); }

// The list's rays are the thread's own pixel's.

#include "./ffx_sssr/ffx_sssr_common.h"

bool IsRayIndexValid(uint index) { return (t_rays.Load(int3(own_pixel, 0)) & 1u) != 0u; }

uint GetRaylist(uint index)
{
  const uint ray = t_rays.Load(int3(own_pixel, 0));
  return PackRayCoords(own_pixel, (ray & 2u) != 0u, (ray & 4u) != 0u, (ray & 8u) != 0u);
}

#include "./ffx_sssr/ffx_sssr_intersect.h"

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  PrepareThread(pixel);
  t_rw_length[pixel] = float2(0.f, -2.f);  // where no ray goes
  Intersect(0u, 0u);
}
