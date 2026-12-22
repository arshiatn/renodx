/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Private ray tracing shader (ray_tracing.hpp), not a game replacement registration: ray-traced sun shadows into
// Unreal's light attenuation before the sun's deferred light draw (red and blue only). They take the place of the game's
// shadow maps on every surface; the light function and per-object channel stays, and so do the baked shadows where the
// game fades to them with the distance (the darker of those and the rays there).
// [OURS: light through leaves, cloth and skin keeps the game's shadow maps: they measure how much material it passes, a
// ray only says blocked, which every such surface facing away from the sun is by itself.]
#include "./sun_attenuation.hlsli"

Texture2D<float> visibility : register(t4);  // traced, 1 lit (the render pixels)

float4 main(float4 position : SV_Position) : SV_Target {
  const int3 pixel = int3(position.xy, 0);
  const SunShadowing sun = ReadSunShadowing(pixel);
  return WriteSunShadowing(sun, min(lerp(1.f, sun.static_shadowing, sun.fade), visibility.Load(pixel)), 1.f);
}
