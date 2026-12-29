/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// AMD's screen-space reflections (ssr_amd.hlsli): what ClassifyTiles and Intersect (ffx_sssr\) read alike.
#ifndef SRC_GAMES_TWATTILA_SSR_AMD_SCENE_HLSLI_
#define SRC_GAMES_TWATTILA_SSR_AMD_SCENE_HLSLI_

#include "./ssr_amd.hlsli"
#include "./reflection_pixel.hlsli"
#include "./ssr_environment.hlsli"

Texture2D<float> t_roughness : register(t0);
Texture2D<float> t_pyramid : register(t1);  // the depth (1 near, 0 far), each further level the nearest of 2 x 2
Texture2D<float4> t_normal : register(t2);
RWTexture2D<float4> t_rw_radiance : register(u0);

// The thread's pixel, and where it stands in the world: AMD's functions are not told.
static uint2 own_pixel;
static float3 own_place;

float FFX_SSSR_LoadDepth(int2 pixel, int mip) { return t_pyramid.Load(int3(pixel, mip)); }
float3 FFX_SSSR_LoadWorldSpaceNormal(int2 pixel) { return normalize(2.f * t_normal.Load(int3(pixel, 0)).xyz - 1.f); }

// The game's cube is not filtered by roughness: its sharpest level at every one, as its own pass reads it.
float3 FFX_SSSR_SampleEnvironmentMap(float3 direction, float perceptual_roughness) { return Environment(direction, own_place); }

// The world's place of what the depth holds at `pixel`, in the game's units.
float3 PlaceAt(uint2 pixel)
{
  const float2 uv = (float2(pixel) + 0.5f) * InverseRenderSize();
  const float4 place = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), t_pyramid.Load(int3(pixel, 0)), 1.f), InvViewProjection());
  return camera_position + place.xyz / place.w * g_units_per_metre;
}

// Once per thread, before AMD's function.
void PrepareThread(uint2 pixel)
{
  own_pixel = pixel;
  own_place = PlaceAt(pixel);
}

#endif  // SRC_GAMES_TWATTILA_SSR_AMD_SCENE_HLSLI_
