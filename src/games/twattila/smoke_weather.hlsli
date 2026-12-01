/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_SMOKE_WEATHER_HLSLI_
#define SRC_GAMES_TWATTILA_SMOKE_WEATHER_HLSLI_

// The streamed particles' weather (rt_core.hpp CaptureParticles: the emitter in the size's w, the emitters' behaviours
// copied from the particle vertex shader's cb3; all zero, no weather, where that shader binds none): rt_smoke and
// smoke_map_list leave it out.
cbuffer cb_vfx_emitter_constants_common : register(b3)
{
  uint4 behaviour_mask[512];
}

// Whether an emitter draws the textures' weather: snow (slice 1) and the fog and haze kept around the camera (slice 7), the
// lit particles' own test (shaders/vfx00*: behaviour_mask's x 0x20000, its y the diffuse slice). Emitters past the table
// read its last row.
bool SmokeWeather(float emitter)
{
  const uint4 behaviour = behaviour_mask[min((uint)emitter, 511u)];
  return (behaviour.x & 0x20000u) != 0u && (behaviour.y == 1u || behaviour.y == 7u);
}

#endif  // SRC_GAMES_TWATTILA_SMOKE_WEATHER_HLSLI_
