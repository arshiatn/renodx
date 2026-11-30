/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_SMOKE_WEATHER_HLSLI_
#define SRC_GAMES_TWATTILA_SMOKE_WEATHER_HLSLI_

// The streamed particles' weather (rt_core.hpp CaptureParticles: the emitter in the size's w, the emitters' behaviours
// copied from the particle vertex shader's cb3): smoke_map_list leaves it out, rt_smoke_census counts it.
cbuffer cb_vfx_emitter_constants_common : register(b3)
{
  uint4 behaviour_mask[512];
}

// Whether an emitter draws the textures' weather (vfx00), `slice` which: 1 snow, 7 the fog and haze kept around the camera.
// Emitters past the table read its last row.
bool SmokeWeather(float emitter, out uint slice)
{
  const uint4 behaviour = behaviour_mask[min((uint)emitter, 511u)];
  slice = behaviour.y;
  return (behaviour.x & 0x20000u) != 0u && (behaviour.y == 1u || behaviour.y == 7u);
}

#endif  // SRC_GAMES_TWATTILA_SMOKE_WEATHER_HLSLI_
