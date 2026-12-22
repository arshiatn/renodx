/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's battle fog (shaders/battlefog00) along a light path that is not the camera's straight ray: what the helper's
// reflections put between a pixel and what its ray met (dlaa_helper/rt_path.hlsli ThroughFog). The curve and the colour are
// the game's own; its numbers stand in the sun texture's texels 10 to 12 (rt_fog_numbers.cs_5_0.hlsl), texel 12's w the
// mark. Texel 9 stays 0: helpers before this file read it as "no fog" (rt_leg_fog.hlsli: Warhammer III's form).
//   a  rgb the fog's sun-lit colour, w the height fog's top over its bottom (metres)
//   b  x the height fog's strength, y 1 / the distance fog's scale in metres, z its start, w its share
//   c  x 1 / the clear distance, y the colour's blend toward the sky, z the add-on's Fog Strength, w the mark
// Texel 13 holds the fog's own colour without the sun. For shader models 4.0 to 6.5: no registers, no arrays.
#ifndef SRC_GAMES_TWATTILA_RT_BATTLE_FOG_HLSLI_
#define SRC_GAMES_TWATTILA_RT_BATTLE_FOG_HLSLI_

static const uint BATTLE_FOG_TEXEL = 10u;  // the sun texture's first texel of four
static const float BATTLE_FOG_MARK = 2.f;
// A ray's first metres bring no haze [NV: dx12_forest_ray_tracing raytrace_beauty_gi.rgen.hlsl:1195, hitT >= 10].
static const float BATTLE_FOG_NEAREST_HIT = 10.f;

// battlefog00's curve: x the opacity over a way of `way` metres, `across` of them level, that ends at `end_height`; y the
// fog's amount before its clear distance (what its colour's blend toward the sky follows). `end_height` is the world's y: the
// game takes the fog's bottom off twice, so its height fog is whole at 0 and gone at a.w.
float2 BattleFogOf(float4 a, float4 b, float4 c, float way, float across, float end_height) {
  const float low = saturate((a.w - end_height) / a.w);
  const float amount = b.x * (low * low * (3.f - 2.f * low)) + saturate(b.w - b.w / exp2(1.44269502f * (way * b.y + b.z)));
  const float clear = min(across * c.x, 1.f);
  return float2(saturate(clear * clear * (3.f - 2.f * clear) * amount * c.z), amount);
}

// The light a ray brings from `hit` to `origin` (a point the camera sees) through the game's fog: dimmed, and the fog's own
// light added, both without the fog's shadows; a ray that meets nothing takes none (the caller's) [NV: dx12_forest_ray_tracing
// raytrace_beauty_gi.rgen.hlsl:1190-1206; haze_guide.h:186-205].
// NVIDIA's haze is an exponential, the game's no: what is left on the ray is what the game leaves over the whole way over
// what it takes from the camera to `origin` anyway (its own fog draw, after the reflections) [OURS: forced by the game's
// curve; RTX Remix's e^x e^y = e^(x + y), resolve.slangh:303, written as a ratio]. Below 1 only: over a hill's top above the
// fog the water in front keeps the fog the game gives it.
// `sky`: the fog's own cube; none bound: no haze, not a black one.
float3 ThroughBattleFog(float4 a, float4 b, float4 c, float3 light_there, float3 camera, float3 origin, float3 hit,
                        TextureCubeArray<float3> sky, SamplerState sky_sampler) {
  const float3 before = origin - camera;
  const float3 leg = hit - origin;
  const float leg_length = length(leg);
  uint side, height, cubes;
  sky.GetDimensions(side, height, cubes);
  if (side == 0u || leg_length < BATTLE_FOG_NEAREST_HIT) return light_there;
  const float front = BattleFogOf(a, b, c, length(before), length(before.xz), origin.y).x;
  const float2 whole = BattleFogOf(a, b, c, length(before) + leg_length, length(before.xz) + length(leg.xz), hit.y);
  const float left = min((1.f - whole.x) / max(1.f - front, 1.f / 1024.f), 1.f);
  // The cube as the game's fog reads it: nothing below the horizon.
  const float3 sky_light = sky.SampleLevel(sky_sampler, float4(leg.x, max(leg.y, 0.f), leg.z, 0.f), 0.f);
  return light_there * left + lerp(a.rgb, sky_light, saturate(2.f * whole.y * c.y)) * (1.f - left);
}

#endif  // SRC_GAMES_TWATTILA_RT_BATTLE_FOG_HLSLI_
