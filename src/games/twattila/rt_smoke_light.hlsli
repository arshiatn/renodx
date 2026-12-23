/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Torch and fire light on smoke and dust (the lit particles' pixel shaders, after ../shared.h): the helper's store of light in
// space at the puff's own place [NV: RTX Remix lights every particle so, dxvk-remix resolve.slangh:158-175; its other
// see-through surfaces only where no lit neighbour is found, composite_alpha_blend.comp.slang:255-268], else the frame's
// brightest listed lights (rt_local_lights.hlsli).
#ifndef SRC_GAMES_TWATTILA_RT_SMOKE_LIGHT_HLSLI_
#define SRC_GAMES_TWATTILA_RT_SMOKE_LIGHT_HLSLI_

#include "./rt_local_lights.hlsli"

#if defined(TWATTILA_SMOKE_LIGHT)

Texture2DArray<float4> t_rt_volume_light : register(t43);  // a cell: the torches' light (not their glow setting); w the sun's share
SamplerState s_rt_volume_linear : register(s11);           // linear, clamp
cbuffer rt_fog_view : register(b10) {
  uint4 rt_fog_state;     // x bits: 2 the store is this frame's; w the frame
  float4 rt_fog_grid;     // near, range (metres), slices, 1 / slices
  float4 rt_fog_rows[3];  // rows 0, 1 and 3 of the view-projection the store was made with
  uint4 rt_fog_cells;     // cells across, down, slices, 0
};

// A particle's light from all sides over a matte wall's facing the lamp: RTX Remix multiplies the particle's colour by
// 0.282094792 (the first spherical harmonic) of the light's irradiance; the game's light colours are that over pi. (Its
// comment at resolve.slangh:170 speaks of a further x 4; its code has none.)
static const float SMOKE_TORCH_LEVEL = 0.886226925f;

// pcg3d [Jarzynski and Olano 2020, "Hash Functions for GPU Rendering", JCGT 9 (3)].
uint3 SmokeLightRandom(uint3 value) {
  value = value * 1664525u + 1013904223u;
  value.x += value.y * value.z;
  value.y += value.z * value.x;
  value.z += value.x * value.y;
  value ^= value >> 16u;
  value.x += value.y * value.z;
  value.y += value.z * value.x;
  value.z += value.x * value.y;
  return value;
}

// `today`: the level with Stronger Torch Light on Smoke off, and in the games without the row.
float3 SmokeTorchLight(float3 world, float2 pixel, float today) {
  const float level = ((SI.smoke_torch_level != 0.f) ? SMOKE_TORCH_LEVEL : today);
  const float4 at = float4(world, 1.f);
  const float depth = dot(at, rt_fog_rows[2]);
  const float2 place = float2(dot(at, rt_fog_rows[0]), dot(at, rt_fog_rows[1])) / max(depth, 1.0002184e-3f) * float2(0.5f, -0.5f) + 0.5f;
  // Not in the store (no store, a view other than the main one, past its range): the listed lights [OURS OP-261: RTX Remix's
  // answer is 0; its store never meets the game's other views].
  [branch]
  if ((rt_fog_state.x & 2u) == 0u || depth <= rt_fog_grid.x || depth >= rt_fog_grid.x + rt_fog_grid.y || any(place != saturate(place))) {
    return RtLocalLightAt(world) * level;
  }
  // The place moves up to 2.5 cells each way across the picture, another way each frame, pixel and puff [NV: 5 cells wide],
  // held at the picture's edge [NV: RTX Remix's fog march, volume_composite_helpers.slangh:160 + volume_lighting.slangh:299-304:
  // moved, held, read; its particles' look-up throws the held ones away, :343].
  const uint3 random = SmokeLightRandom(uint3(uint2(pixel), rt_fog_state.w ^ asuint(depth)));
  const float2 moved = saturate(place + (((float2)(random.xy >> 8u) * exp2(-24.f)) - 0.5f) * 5.f / (float2)rt_fog_cells.xy);
  // Smooth across by the sampler, between the two nearest slices by hand.
  const float slice = max(sqrt((depth - rt_fog_grid.x) / rt_fog_grid.y) * rt_fog_grid.z - 0.5f, 0.f);
  const float lower = floor(slice);
  const float3 light = lerp(t_rt_volume_light.SampleLevel(s_rt_volume_linear, float3(moved, lower), 0.f).rgb,
                            t_rt_volume_light.SampleLevel(s_rt_volume_linear, float3(moved, min(lower + 1.f, rt_fog_grid.z - 1.f)), 0.f).rgb,
                            slice - lower);
  return light * (asfloat(rt_light_count.y) * level);
}

#else

float3 SmokeTorchLight(float3 world, float2 pixel, float today) { return RtLocalLightAt(world) * today; }

#endif

#endif  // SRC_GAMES_TWATTILA_RT_SMOKE_LIGHT_HLSLI_
