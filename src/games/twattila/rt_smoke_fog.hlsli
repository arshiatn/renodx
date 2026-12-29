/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The light of the fog between the eye and a puff (the lit particles' pixel shaders, behind their constant buffers and ./rt_smoke_light.hlsli):
// 12 points on the way, each with the sun's share and the torches' light out of the store at its own place, weighed by the fog that the game
// lays there. As RTX Remix does it for the fog before her particles [NV: dxvk-remix a437ee8 composite.comp.slang:583-598; the walk RTXDI remix branch
// volume_composite_helpers.slangh:115-202, written anew]. Not the fog march's picture: that is the whole ray's light, a torch behind the puff in it.
#ifndef SRC_GAMES_TWATTILA_RT_SMOKE_FOG_HLSLI_
#define SRC_GAMES_TWATTILA_RT_SMOKE_FOG_HLSLI_

#if !defined(BATTLE_FOG_CURVE_ONLY)
#define BATTLE_FOG_CURVE_ONLY
#endif
#include "./rt_battle_fog.hlsli"

#if defined(TWATTILA_SMOKE_LIGHT)
#include "./noise.hlsli"

static const uint SMOKE_FOG_POINTS = 12u;             // [NV: a quarter of the store's slices, 48 in every step she ships, rtx_global_volumetrics.cpp:202-208]
static const float SMOKE_FOG_LEAST = 1.f / 1024.f;  // less fog than that before the puff: nobody sees its light

// rgb: the torches' mean light in that fog, the glow setting in it (as RtFogLights); w: the share of the sun that reaches it.
float4 SmokeFogBefore(float3 world, float2 pixel) {
  float4 before = float4(0.f, 0.f, 0.f, 1.f);
  [branch]
  if ((rt_fog_state.x & 16u) != 0u) {
    float4 a, b, c;
    // The draw's own fog at the add-on's Fog Strength: the weights add up to the opacity it is laid on with.
    BattleFogNumbers(g_fog_distance_start, g_fog_distance_strength, g_fog_distance_scale, g_fog_height_bottom, g_fog_height_top, g_fog_height_strength,
                     g_fog_colour_blend, g_fog_clear_distance, SI.fog_strength, a, b, c);
    const float3 way = world - camera_position;
    const float whole = length(way);
    const float level = length(way.xz);
    const float opacity = BattleFogOf(a, b, c, whole, level, world.y).x;
    [branch]
    if (opacity >= SMOKE_FOG_LEAST) {
      // From the eye to the puff the place in the picture stays and the view depth grows with the way.
      const float4 clip = float4(world, 1.f);
      const float depth = dot(clip, rt_fog_rows[2]);
      const float2 place = float2(dot(clip, rt_fog_rows[0]), dot(clip, rt_fog_rows[1])) / max(depth, 1.0002184e-3f) * float2(0.5f, -0.5f) + 0.5f;
      // Half a slice short of the puff, so no light leaks from behind it, and not past the store [NV: volume_composite_helpers.slangh:117-125].
      const float reach = clamp(whole - rt_fog_grid.y * rt_fog_grid.w * 0.5f, 0.f, rt_fog_grid.y);
      float last = 0.f;
      float weights = 0.f;
      float sun = 0.f;
      float3 light = 0.f;
      [loop]
      for (uint index = 0u; index < SMOKE_FOG_POINTS; ++index) {
        const float3 random = WhiteNoise(uint2(pixel), (rt_fog_state.w * 16u + index) ^ asuint(whole));
        const float t = ((float)(index + 1u) + random.x) / (float)(SMOKE_FOG_POINTS + 1u);  // [NV: :143-145, squared as the slices]
        const float share = t * t * reach / whole;
        const float fog = max(BattleFogOf(a, b, c, whole * share, level * share, camera_position.y + way.y * share).x, last);
        const float weight = fog - last + 1e-6f;  // never a sum of 0, where the fog begins behind the last point
        last = fog;
        float4 at = SmokeStorePlace(place, max(depth * share, rt_fog_grid.x));
        // Moved across, farther where the cell is young [NV: :155-160, calculateJitteredFroxelUvw].
        at.xy = saturate(at.xy + (random.yz - 0.5f) * lerp(1.5f, 15.f, saturate(1.f - SmokeStoredAge(at))) / (float2)rt_fog_cells.xy);
        const float4 stored = SmokeStored(at);
        sun += weight * SmokeSunOf(stored, at);
        [branch]
        if ((rt_fog_state.x & 2u) != 0u) light += weight * SmokeTorchesOf(stored.xyz, at);
        weights += weight;
      }
      // Fog past the store's end has no shadow and no torch [NV: :204-214 lets the fog go on there without light; CryEngine, Volumetric Fog: out of
      // the range the analytic fog, sunlight without shadow].
      const float in_store = min(rt_fog_grid.y / whole, 1.f);
      const float beyond = saturate((opacity - BattleFogOf(a, b, c, whole * in_store, level * in_store, camera_position.y + way.y * in_store).x) / opacity);
      before = float4(light / weights * ((1.f - beyond) * asfloat(rt_light_count.y)), lerp(sun / weights, 1.f, beyond));
    }
  }
  return before;
}

#else

float4 SmokeFogBefore(float3 world, float2 pixel) { return float4(0.f, 0.f, 0.f, 1.f); }

#endif

#endif  // SRC_GAMES_TWATTILA_RT_SMOKE_FOG_HLSLI_
