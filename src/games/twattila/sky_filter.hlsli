/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sky as rough things mirror it (sky_filter.hpp; R-2839): the game's cube filtered once for each change of weather, its levels by
// roughness, after the method of NVIDIA's RTXPT (1.9.0, Rtxpt/Shaders/Libraries/LightsBaker/CubemapProcessing.hlsl:97-157, read at
// Rtxpt/Shaders/IntroSample/DeferredLightingCombine.hlsl:81-91). The game's reflection pass mixes the cube with the sunlit map by how
// far a ray goes down, and the map's colour depends on the place, so here a is the map's share, filtered as the light is
// [OURS OP-670: hers has no such mix and writes 1; one lobe sees both].
#ifndef SRC_GAMES_TWATTILA_SKY_FILTER_HLSLI_
#define SRC_GAMES_TWATTILA_SKY_FILTER_HLSLI_

// Level = roughness x this [NV: EnvMapBaker.cpp:818-878, DeferredLightingCombine.hlsl:86].
static const float SKY_LAST_LEVEL = 7.f;

// What a surface of `roughness` mirrors along `direction`: the sky's light, and in a how much of the sunlit map to add. `linear_clamp`
// has no bias (the game's own sampler wraps and carries one).
float4 FilteredSky(TextureCube<float4> filtered, SamplerState linear_clamp, float3 direction, float roughness)
{
  return filtered.SampleLevel(linear_clamp, direction, roughness * SKY_LAST_LEVEL);
}

// Whether the map from above shows land where its colour is `map`. The game leaves it plain white, exactly 1, where it painted none (the open
// sea, the rim round a battle): 25 to 85 % of five saved maps, whose land ends at .968 in its darkest channel, as the game's brightest snow does.
// For the map at its full size; rt_ground.cs_5_0.hlsl reads a small level, where the coast is mixed into the white, and has a lower bar.
bool MapShowsLand(float3 map)
{
  return any(map < 0.995f);
}

// The way to a texel of a cube's face, not of length 1. `uv`: 0 to 1 over the face.
float3 CubeDirection(uint face, float2 uv)
{
  const float2 place = uv * 2.f - 1.f;
  [branch]
  switch (face)
  {
    case 0u: return float3(1.f, -place.y, -place.x);
    case 1u: return float3(-1.f, -place.y, place.x);
    case 2u: return float3(place.x, 1.f, place.y);
    case 3u: return float3(place.x, -1.f, -place.y);
    case 4u: return float3(place.x, -place.y, 1.f);
    default: return float3(-place.x, -place.y, -1.f);
  }
}

#endif  // SRC_GAMES_TWATTILA_SKY_FILTER_HLSLI_
