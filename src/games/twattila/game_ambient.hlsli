/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_GAME_AMBIENT_HLSLI_
#define SRC_GAMES_TWATTILA_GAME_AMBIENT_HLSLI_

// The game's own ambient light at `normal`: its cube, higher than wide (the game's own 1, 4, 1), and its scale. `sun`: rt_sun.cs_5_0.hlsl's.
float3 GameAmbient(Texture2D<float4> sun, float3 normal)
{
  const float3 direction = normalize(normal * float3(1.f, 4.f, 1.f));
  const float3 share = direction * direction;
  const uint3 side = uint3(3u, 5u, 7u) + ((direction < 0.f) ? 1u : 0u);
  return (sun.Load(int3(side.x, 0, 0)).rgb * share.x + sun.Load(int3(side.y, 0, 0)).rgb * share.y + sun.Load(int3(side.z, 0, 0)).rgb * share.z) * sun.Load(int3(4, 0, 0)).w;
}

#endif  // SRC_GAMES_TWATTILA_GAME_AMBIENT_HLSLI_
