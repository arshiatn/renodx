/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The game's fog between a mirror and what a screen-space ray met there (ssr_nvidia.cs, ssr_amd_intersect.cs; R-2893). NVIDIA's rule
// for every part of a path behind the first, which no pass on the finished picture can bring back: dimmed, and the fog's own light
// added, where the ray met something; a ray that met nothing takes none [NV: dx12_forest_ray_tracing
// raytrace_beauty_gi.rgen.hlsl:1189-1206, :1515-1521]. Nothing is taken off first: the picture the rays read is from before the
// game's one fog draw. (A battle river's own light alone holds that fog already, in the picture itself as in a mirror: 0x2E9F5935,
// R-2674.) After it that draw covers the mirror's own way to the eye.
// Behind ssr_environment.hlsli (s_linear_clamp) and the pass's camera_position.
#ifndef SRC_GAMES_TWATTILA_SSR_HAZE_HLSLI_
#define SRC_GAMES_TWATTILA_SSR_HAZE_HLSLI_

#include "./rt_battle_fog.hlsli"

// battle_fog.hpp LastFrames; null: no haze.
Texture2D<float4> t_fog : register(t8);
TextureCubeArray<float3> t_fog_sky : register(t9);

// `start` and `hit`: places in the world, in the game's units (the curve reads heights).
float3 ThroughHaze(float3 light, float3 start, float3 hit)
{
  const float4 last = t_fog.Load(int3(BATTLE_FOG_TEXEL + 2u, 0, 0));
  [branch]
  if (last.w != BATTLE_FOG_MARK) return light;
  const float4 fog = BattleFogOnWay(t_fog.Load(int3(BATTLE_FOG_TEXEL, 0, 0)), t_fog.Load(int3(BATTLE_FOG_TEXEL + 1u, 0, 0)), last,
                                    camera_position, start, hit, t_fog_sky, s_linear_clamp);
  return light * fog.w + fog.rgb;
}

#endif  // SRC_GAMES_TWATTILA_SSR_HAZE_HLSLI_
