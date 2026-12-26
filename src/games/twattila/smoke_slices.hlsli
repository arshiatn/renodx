/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_SMOKE_SLICES_HLSLI_
#define SRC_GAMES_TWATTILA_SMOKE_SLICES_HLSLI_

// The streamed particles' emitter behaviours (rt_core.hpp CaptureParticles: the emitter in the size's w, the emitters'
// behaviours copied from the particle vertex shader's cb3; all zero where that shader binds none): rt_smoke and
// smoke_map_list leave diffuse slices 1 and 7 out.
cbuffer cb_vfx_emitter_constants_common : register(b3)
{
  uint4 behaviour_mask[512];
}

// An emitter's behaviour row. Deviation: ours. Emitters past the table read its last row (vfx00 reads zero there: none of
// the two slices).
uint4 EmitterBehaviour(float emitter)
{
  return behaviour_mask[min((uint)emitter, 511u)];
}

// Whether an emitter draws diffuse slice 1 (glow_cells_a: sparks, rain, snow) or 7 (flame_cells_v1: blood mist, sandstorm)
// of a battle's 25; the campaign map loads fewer pictures, their numbers there are not known. The lit particles' own test (shaders/vfx00*: behaviour_mask's x 0x20000, its y the diffuse slice; the add-on's VFX Brightness
// rows vfxsnow / vfxweather).
bool DiffuseSlice1Or7(float emitter)
{
  const uint4 behaviour = EmitterBehaviour(emitter);
  return (behaviour.x & 0x20000u) != 0u && (behaviour.y == 1u || behaviour.y == 7u);
}

#if defined(RT_SMOKE_CENSUS)
// rt_smoke_census (tests only): the same test, `slice` its emitter's diffuse slice.
bool DiffuseSlice1Or7(float emitter, out uint slice)
{
  slice = EmitterBehaviour(emitter).y;
  return DiffuseSlice1Or7(emitter);
}
#endif

#endif  // SRC_GAMES_TWATTILA_SMOKE_SLICES_HLSLI_
