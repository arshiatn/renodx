/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Torch and fire light on smoke and dust (the lit particles' pixel shaders, after ../shared.h): every torch near the puff, added up at its own
// place [NV: dx12_forest_ray_tracing 86e32b7 froxel_sampling.h:146-324], times the share of that light which arrives there, out of the helper's
// store of light in space [NV: RTX Remix lights every particle by such a store, dxvk-remix resolve.slangh:158-175] [OURS OP-301]. Without a
// store the frame's brightest listed lights (rt_local_lights.hlsli).
#ifndef SRC_GAMES_TWATTILA_RT_SMOKE_LIGHT_HLSLI_
#define SRC_GAMES_TWATTILA_RT_SMOKE_LIGHT_HLSLI_

#include "./rt_local_lights.hlsli"

#if defined(TWATTILA_SMOKE_LIGHT)

Texture2DArray<float4> t_rt_volume_light : register(t43);  // a cell: the torches' light (not their glow setting); w the sun's share
Texture2D<uint4> t_rt_smoke_torches : register(t44);       // the torches the set was lit by, and their places on the ground (dlaa_bridge.h)
Texture2DArray<float> t_rt_volume_all : register(t45);     // the torches' brightness without their shadows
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

// t_rt_smoke_torches (dlaa_bridge.h RT_SMOKE_TORCH_ROW, RT_SMOKE_ENTRY_ROW; dlaa_helper/rt_light_list.hpp's grid).
static const uint SMOKE_TORCH_ROW = 8u;
static const uint SMOKE_ENTRY_ROW = 72u;
static const float SMOKE_GRID_SIDE = 160.f;  // cells
static const float SMOKE_GRID_CELL = 16.f;   // metres
static const uint SMOKE_TORCHES_A_PLACE = 256u;  // the loop's end in a torn table; the busiest place seen has 121
static const uint SMOKE_TORCH_LINEAR = 1u;       // dlaa_bridge.h RT_LIGHT_LINEAR

// Where ground cell `cell`'s torches begin among the entries.
uint SmokeEntryStart(uint cell) { return t_rt_smoke_torches.Load(int3((cell >> 2u) & 1023u, 1u + (cell >> 12u), 0))[cell & 3u]; }

// Every torch of the place's piece of ground, at the place itself, without shadows.
float3 SmokeTorchesAt(float3 world) {
  const float3 from_eye = world - asfloat(t_rt_smoke_torches.Load(int3(1, 0, 0)).xyz);
  const float2 cell = floor((world.xz - asfloat(t_rt_smoke_torches.Load(int3(2, 0, 0)).xy)) / SMOKE_GRID_CELL);
  float3 light = 0.f;
  [branch]
  if (all(cell >= 0.f) && all(cell < SMOKE_GRID_SIDE)) {
    const uint number = (uint)((cell.y * SMOKE_GRID_SIDE) + cell.x);
    const uint first = SmokeEntryStart(number);
    const uint end = min(SmokeEntryStart(number + 1u), first + SMOKE_TORCHES_A_PLACE);
    uint4 four = 0u;
    [loop]
    for (uint entry = first; entry < end; ++entry) {
      // Four entries a texel, read once.
      if (entry == first || (entry & 3u) == 0u) four = t_rt_smoke_torches.Load(int3((entry >> 2u) & 1023u, SMOKE_ENTRY_ROW + (entry >> 12u), 0));
      const uint torch = four[entry & 3u];
      const int3 texel = int3((torch & 511u) * 2u, SMOKE_TORCH_ROW + (torch >> 9u), 0);
      const float4 place = asfloat(t_rt_smoke_torches.Load(texel));
      const float falloff = saturate(1.f - (distance(place.xyz, from_eye) / max(place.w, 1e-3f)));
      [branch]
      if (falloff > 0.f) {
        const uint4 colour = t_rt_smoke_torches.Load(texel + int3(1, 0, 0));
        light += asfloat(colour.rgb) * (((colour.w & SMOKE_TORCH_LINEAR) != 0u) ? falloff : (falloff * falloff));
      }
    }
  }
  return light;
}

// The share of the torches' light that arrives at the store's `place` (across, down) and `depth`: two averages, divided last [Heitz, Hill, McGuire
// 2018, eq. 25; both near 0: 1, section 4.2]. Not moved: RTX Remix's own drawn particles read so [NV: a437ee8 dust_particles_vertex.vert.slang:33,
// VOLUME_LIGHTING_NO_JITTER, :104-110]; its move of 5 cells is for particles a ray meets. Past the sides and the end: the edge's share, behind the
// camera all of it [OURS OP-261].
float SmokeTorchShare(float2 place, float depth) {
  [branch]
  if (depth <= rt_fog_grid.x) return 1.f;
  const float2 held = saturate(place);
  // Smooth across by the sampler, between the two nearest slices by hand.
  const float slice = clamp(sqrt((depth - rt_fog_grid.x) / rt_fog_grid.y) * rt_fog_grid.z - 0.5f, 0.f, rt_fog_grid.z - 1.f);
  const float lower = floor(slice);
  const float upper = min(lower + 1.f, rt_fog_grid.z - 1.f);
  const float arrives = dot(lerp(t_rt_volume_light.SampleLevel(s_rt_volume_linear, float3(held, lower), 0.f).rgb,
                                 t_rt_volume_light.SampleLevel(s_rt_volume_linear, float3(held, upper), 0.f).rgb, slice - lower),
                            float3(0.2126f, 0.7152f, 0.0722f));
  const float whole = lerp(t_rt_volume_all.SampleLevel(s_rt_volume_linear, float3(held, lower), 0.f),
                           t_rt_volume_all.SampleLevel(s_rt_volume_linear, float3(held, upper), 0.f), slice - lower);
  return (whole > 1e-3f) ? saturate(arrives / whole) : 1.f;
}

// `today`: the level with Stronger Torch Light on Smoke off, and in the games without the row.
float3 SmokeTorchLight(float3 world, float today) {
  const float level = ((SI.smoke_torch_level != 0.f) ? SMOKE_TORCH_LEVEL : today);
  // No store this frame: the listed lights [OURS OP-261].
  [branch]
  if ((rt_fog_state.x & 2u) == 0u) return RtLocalLightAt(world) * level;
  const float4 at = float4(world, 1.f);
  const float depth = dot(at, rt_fog_rows[2]);
  const float2 place = float2(dot(at, rt_fog_rows[0]), dot(at, rt_fog_rows[1])) / max(depth, 1.0002184e-3f) * float2(0.5f, -0.5f) + 0.5f;
  const float share = SmokeTorchShare(place, depth);
  // A table that is not whole (more entries than it holds): the listed lights, whose glow setting is in them already.
  [branch]
  if (t_rt_smoke_torches.Load(int3(0, 0, 0)).w == 0u) return RtLocalLightAt(world) * (share * level);
  return SmokeTorchesAt(world) * (asfloat(rt_light_count.y) * share * level);
}

#else

float3 SmokeTorchLight(float3 world, float today) { return RtLocalLightAt(world) * today; }

#endif

#endif  // SRC_GAMES_TWATTILA_RT_SMOKE_LIGHT_HLSLI_
