/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The game's environment as its reflection pass reads it (ssr00, ssr01), for the screen-space reflections' own compute passes
// (ssr_nvidia.cs, ssr_amd_classify.cs, ssr_amd_intersect.cs), which bind the pass's constants, the sky filtered by roughness
// (sky_filter.hlsli) and the map here, and for the half-size reflections' second blur, whose own slots stand behind it already.
// rt_ground.cs reads the map and the lighting alone.
#ifndef SRC_GAMES_TWATTILA_SSR_ENVIRONMENT_HLSLI_
#define SRC_GAMES_TWATTILA_SSR_ENVIRONMENT_HLSLI_

#include "./sky_filter.hlsli"

#ifndef SSR_ENVIRONMENT_SLOTS
cbuffer environment_lighting : register(b2)
#else
cbuffer environment_lighting : register(b11)  // ssr_nvidia.hpp OnBlurDraw
#endif
{
  // The reflection pass's own (its b1 and, below, b2).
  float3 sun_direction : packoffset(c0.y);
  float3 sun_colour : packoffset(c1);
  float3 g_deep_water_colour : packoffset(c8);
  float g_hdr_on : packoffset(c11);
}

#ifndef SSR_ENVIRONMENT_SLOTS
cbuffer environment_map : register(b3)
#else
cbuffer environment_map : register(b12)
#endif
{
  float4 g_terrain_offset_scale : packoffset(c4);
}

#ifndef SSR_ENVIRONMENT_SLOTS
TextureCube<float4> t_environment : register(t5);  // sky_filter.hpp Ready
Texture2D<float4> t_terrain : register(t6);        // the map's colours from above
SamplerState s_linear_clamp : register(s0);
#else
TextureCube<float4> t_environment : register(t52);
Texture2D<float4> t_terrain : register(t53);
#endif

// The sun's light on a map of the squared colour `ground`.
float3 SunlitGround(float3 ground)
{
  return ground * sun_colour * (saturate(-sun_direction.y) * ((g_hdr_on > 0.f) ? 0.004f : 1.f));
}

// The light of the sunlit map where its colour is `map`; where the game painted no land, the deep sea's own colour in the same sun. The game's own
// reflections mirror a white floor there, 17 to 24 x brighter than the sea [NV for one colour under the horizon: Donut sky.hlsli:35-37]
// [OURS OP-697: which colour: the game's ocean shader's].
float3 SunlitMap(float3 map)
{
  return SunlitGround(MapShowsLand(map) ? (map * map) : g_deep_water_colour);
}

// Where the map shows `place` (world).
float2 MapPlace(float3 place)
{
  return g_terrain_offset_scale.xy + place.xz / g_terrain_offset_scale.wz;
}

// The game's environment as a surface of `roughness` mirrors it along `direction`: the cube above the horizon, the sunlit map's
// colour, `map`, the more the ray goes down (ssr01's own mix, in the filtered sky's a).
float3 EnvironmentOverMap(float3 direction, float3 map, float roughness)
{
  const float4 sky = FilteredSky(t_environment, s_linear_clamp, direction, roughness);
  return sky.rgb + sky.a * SunlitMap(map);
}

#ifndef SSR_ENVIRONMENT_SLOTS
// The same at `place` (world), for the compute passes: they know no step to the next pixel and read the map's first level.
float3 Environment(float3 direction, float3 place, float roughness)
{
  return EnvironmentOverMap(direction, t_terrain.SampleLevel(s_linear_clamp, MapPlace(place), 0.f).rgb, roughness);
}
#endif

#endif  // SRC_GAMES_TWATTILA_SSR_ENVIRONMENT_HLSLI_
