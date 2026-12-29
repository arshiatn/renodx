/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The game's environment as its reflection pass reads it (ssr00, ssr01), for the screen-space reflections' own compute passes
// (ssr_nvidia.cs, ssr_amd_classify.cs, ssr_amd_intersect.cs), which bind the pass's constants, cube and map here.
#ifndef SRC_GAMES_TWATTILA_SSR_ENVIRONMENT_HLSLI_
#define SRC_GAMES_TWATTILA_SSR_ENVIRONMENT_HLSLI_

// The reflection pass's own (its b1 and b2).
cbuffer lighting_VS_PS : register(b2)
{
  float3 sun_direction : packoffset(c0.y);
  float3 sun_colour : packoffset(c1);
  float g_hdr_on : packoffset(c11);
}

cbuffer parameters : register(b3)
{
  float4 g_terrain_offset_scale : packoffset(c4);
}

TextureCube<float4> t_environment : register(t5);
Texture2D<float4> t_terrain : register(t6);   // the map's colours from above
SamplerState s_linear_clamp : register(s0);

// The map's colour in the sun's light, as the game shows it under the horizon.
float3 SunlitMap(float3 map)
{
  return map * map * sun_colour * (saturate(-sun_direction.y) * ((g_hdr_on > 0.f) ? 0.004f : 1.f));
}

// The game's environment along `direction` from `place` (world), as its reflection pass reads it (ssr01): the cube above the
// horizon, the sunlit map's colour the more the ray goes down.
float3 Environment(float3 direction, float3 place)
{
  const float3 above = t_environment.SampleLevel(s_linear_clamp, float3(direction.x, max(direction.y, 0.f), direction.z), 0.f).rgb;
  const float3 map = t_terrain.SampleLevel(s_linear_clamp, g_terrain_offset_scale.xy + place.xz / g_terrain_offset_scale.wz, 0.f).rgb;
  return lerp(above, SunlitMap(map), saturate(-direction.y));
}

#endif  // SRC_GAMES_TWATTILA_SSR_ENVIRONMENT_HLSLI_
