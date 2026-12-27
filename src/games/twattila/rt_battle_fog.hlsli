/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */
/*
 * Parts of this file come from NVIDIA's forest ray tracing sample (dx12_forest_ray_tracing 86e32b7, fog_march_segment.h), changed:
 * BattleFogStretch, with the ends of the game's own fog.
 * SPDX-FileCopyrightText: Copyright (c) 2025-2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// Attila's battle fog (shaders/battlefog00) along a light path that is not the camera's straight ray: what the helper's
// paths put between a surface and what its ray met (dlaa_helper/rt_path.hlsli FogBetween), and what it takes of a real
// torch's light on the way to what it lights (dlaa_helper/rt_camera.hlsli TorchFogLeft). The curve and the colour are
// the game's own; its numbers stand in the sun texture's texels 10 to 12 (rt_fog_numbers.cs_5_0.hlsl), texel 12's w the
// mark. A reader asks the mark, never the numbers' age: the add-on takes it away when the fog is gone (rt_core.hpp Trace).
// The sun texture's texels 9 to 15, all the fog's forms:
//   10 to 13, mark 2 in 12.w: this one. 13.w is free (which game's variant of the curve).
//   9 to 13, mark 1 in 9.w: Warhammer III's (rt_leg_fog.hlsli). 12.w is the dust's density there: a reader of both forms asks 9.w
//   first. Texel 9 is 0 in this form, helpers before this file read that as "no fog".
//   Mark 3 in 12.w is kept for a fog whose density falls with height. 14 and 15 are free.
//   a  rgb the fog's sun-lit colour, w the height fog's top over its bottom (metres)
//   b  x the height fog's strength, y 1 / the distance fog's scale in metres, z its start, w its share
//   c  x 1 / the clear distance, y the colour's blend toward the sky, z the add-on's Fog Strength, w the mark
// Texel 13: rgb the fog's own colour without the sun, w 0. For shader models 4.0 to 6.5: no registers, no arrays.
#ifndef SRC_GAMES_TWATTILA_RT_BATTLE_FOG_HLSLI_
#define SRC_GAMES_TWATTILA_RT_BATTLE_FOG_HLSLI_

static const uint BATTLE_FOG_TEXEL = 10u;  // the sun texture's first texel of four
static const float BATTLE_FOG_MARK = 2.f;

// What the game's fog keeps where the sun does not reach it: of its sun-lit colour, and of the sky's colour in it
// [NV: dx12_forest_ray_tracing fog_common.h:369, :375, Apache-2.0].
static const float FOG_KEEPS_SUN = 0.2f;
static const float FOG_KEEPS_SKY = 0.65f;

// The add-on's Fog Strength on a fog's opacity: it scales the fog's density [NV: dx12_forest_ray_tracing renderer_scene.cpp:1858-1889, one
// strength over all her densities], so what the fog lets through takes it as its power (Beer-Lambert). 1: the game's own number, untouched.
// The game's fog hides everything from a finite way on, which no density does: what lets less than 0.001 through counts as 0.001, as
// NVIDIA's own step from what is let through to a density has it [NV: compositing.comp.hlsl:543, -log(max(transmittance, 0.001)); her
// march ends there too, fog_common.h:245]. Without that a strength under 1 ends in a hard wall of fog.
static const float FOG_SOLID_LEFT = 0.001f;
float FogOfStrength(float opacity, float strength) {
  return (strength == 1.f) ? opacity : 1.f - pow(max(1.f - opacity, FOG_SOLID_LEFT), strength);
}

// battlefog00's curve: x the opacity over a way of `way` metres, `across` of them level, that ends at `end_height`; y the
// fog's amount before its clear distance (what its colour's blend toward the sky follows). `end_height` is the world's y: the
// game takes the fog's bottom off twice, so its height fog is whole at 0 and gone at a.w.
float2 BattleFogOf(float4 a, float4 b, float4 c, float way, float across, float end_height) {
  const float low = saturate((a.w - end_height) / a.w);
  const float amount = b.x * (low * low * (3.f - 2.f * low)) + saturate(b.w - b.w / exp2(1.44269502f * (way * b.y + b.z)));
  const float clear = min(across * c.x, 1.f);
  return float2(FogOfStrength(saturate(clear * clear * (3.f - 2.f * clear) * amount), c.z), amount);
}

// The curve's numbers (a's w, b and c) out of the game's own fog constants: the one place they are worked out, for the texels
// (rt_fog_numbers.cs_5_0.hlsl) and for a draw that has the constants bound (rt_smoke_fog.hlsli).
// (The game divides by 0 at strength 1; every strength below it is over the 1e-6. From a way of 0.1 mm on the same fog, and no
// infinite number, which a reader's compiler may take for impossible.)
void BattleFogNumbers(float distance_start, float distance_strength, float distance_scale, float height_bottom, float height_top, float height_strength,
                      float colour_blend, float clear_distance, float strength, out float4 a, out float4 b, out float4 c) {
  a = float4(0.f, 0.f, 0.f, height_top - height_bottom);
  b = float4(height_strength, 1.f / max(1000.f * (1.f - saturate(distance_strength)), 1e-6f), (1.f - saturate(distance_start)) * 8.f - 4.f, distance_scale);
  c = float4(1.f / max(0.00100000005f, clear_distance), colour_blend, strength, BATTLE_FOG_MARK);
}

// The stretch of a camera ray that can hold any of the game's fog (x from, y to, in the game's units, as BattleFogOf's; `level`
// and `climb`: how far level and up a unit of the ray goes); x >= y: none. Outside it the curve moves by at most e^-12 [NV: dx12_forest_ray_tracing
// fog_march_segment.h:62-117, Apache-2.0; hers from her fog's ceiling, here the distance fog's start and the height fog's top].
float2 BattleFogStretch(float4 a, float4 b, float4 c, float way, float level, float eye_height, float climb) {
  float2 stretch = float2(way, 0.f);
  if (b.w > 0.f) stretch = float2(max(-b.z / b.y, 0.f), max(1.f / max(level * c.x, 1e-9f), (12.f - b.z) / b.y));
  const float over = eye_height - a.w;
  if (b.x > 0.f && (over < 0.f || climb < 0.f)) {
    stretch.x = min(stretch.x, max(over, 0.f) / max(-climb, 1e-9f));
    stretch.y = max(stretch.y, (climb > 0.f) ? -over / climb : way);
  }
  return clamp(stretch, 0.f, way);
}

// The fog march's alpha (dlaa_helper/rt_fog_march.hlsl): the sun's share of the fog on the ray, 0 to 1. Under 0 this frame's ray had no fog:
// -0.25 to -0.75 the share an older frame saw there, FOG_MARCH_NO_DATA none yet. Whoever filters it takes an older value only where no
// texel of this frame is beside it [NV: NRD REBLUR_HitDistReconstruction.cs.hlsl:129-133, a sample without data has no weight].
static const float FOG_MARCH_NO_DATA = -1.f;
float OldFogShare(float share) { return -0.25f - 0.5f * share; }
float FogShareOf(float stored) { return (stored < 0.f) ? saturate(-0.5f - 2.f * stored) : stored; }

#if !defined(BATTLE_FOG_CURVE_ONLY)  // battlefog00 and 01 (shader models 4.0, 4.1) want the curve alone; cube arrays start at 4.1
// The game's fog on a ray's way from `hit` to `origin`: rgb the fog's own light, w what is left of the light beyond it (the ray
// brings light x w + rgb), both without the fog's shadows. `camera`: the eye, where it sees `origin`; else `origin` itself, the way
// alone (a path's later parts). A ray that meets nothing: `hit` at the far plane (rt_path.hlsli SkyThroughFog) [NV: dx12_forest_ray_tracing
// raytrace_beauty_gi.rgen.hlsl:1190-1206; haze_guide.h:186-205].
// NVIDIA's haze is an exponential, the game's no: what is left on the ray is what the game leaves over the whole way over
// what it takes from the camera to `origin` anyway (its own fog draw, after the reflections) [OURS: forced by the game's
// curve; RTX Remix's e^x e^y = e^(x + y), resolve.slangh:303, written as a ratio]. Below 1 only: over a hill's top above the
// fog the water in front keeps the fog the game gives it.
// No nearest hit, as RTX Remix [NV: resolve.slangh:371-375]. NVIDIA's forest sample leaves out a ray's first 10 m (raytrace_beauty_gi.rgen.hlsl:1195), where its haze takes at most 0.1 %
// (haze_guide.h:48 x 10 m x the demo's 0.2, renderer_scene.cpp:734), a skip nobody sees. The game's fog can hide everything
// within 10 m. BATTLE_FOG_NEAREST_HIT (tests): NVIDIA's number as it stands, in the battle's units (metres; on the campaign
// map 10 units are 250 m).
// `sky`: the fog's own cube; none bound: no haze, not a black one.
float4 BattleFogOnWay(float4 a, float4 b, float4 c, float3 camera, float3 origin, float3 hit, TextureCubeArray<float3> sky,
                      SamplerState sky_sampler) {
  const float3 before = origin - camera;
  const float3 leg = hit - origin;
  const float leg_length = length(leg);
  uint side, height, cubes;
  sky.GetDimensions(side, height, cubes);
  if (side == 0u) return float4(0.f, 0.f, 0.f, 1.f);
#if defined(BATTLE_FOG_NEAREST_HIT)
  if (leg_length < BATTLE_FOG_NEAREST_HIT) return float4(0.f, 0.f, 0.f, 1.f);
#endif
  const float front = BattleFogOf(a, b, c, length(before), length(before.xz), origin.y).x;
  const float2 whole = BattleFogOf(a, b, c, length(before) + leg_length, length(before.xz) + length(leg.xz), hit.y);
  // [OURS] 1 / 1024, against a division by 0: where the game's fog hides the water itself, nothing of the ray is seen.
  const float left = (1.f - whole.x) / max(1.f - front, 1.f / 1024.f);
  if (left >= 1.f) return float4(0.f, 0.f, 0.f, 1.f);
  // The cube as the game's fog reads it: nothing below the horizon. (Without the add-on's Sky Smoothing: the copy the helper
  // gets is a mean of the cube's texels anyway.)
  const float3 sky_light = sky.SampleLevel(sky_sampler, float4(leg.x, max(leg.y, 0.f), leg.z, 0.f), 0.f);
  return float4(lerp(a.rgb, sky_light, saturate(2.f * whole.y * c.y)) * (1.f - left), left);
}

// How far that way goes where a ray meets nothing, in metres: the battles' far plane, where the game's fog draw finds the sky.
static const float SKY_FOG_DISTANCE = 13000.f;

// The game's sky cube through that fog: `sky` its colour with the clouds in it, a how much of the bare sky is seen past them, `bare` the bare
// sky, `light` and `left` the fog's over SKY_FOG_DISTANCE, each one value and no sum. For the shine by the ray (rt_path.hlsli SkyThroughFog,
// which says why the fog lies on the bare sky alone), for the matte light in the map (rt_env_bake.hlsl). A macro: from a function dxc
// (1.9.2609.5) puts the same instructions of the paths' kernels in another order.
#define BATTLE_SKY_OF(sky, light, left, bare) max(sky.rgb + sky.a * (light - bare * (1.f - left)), 0.f)

#endif  // !defined(BATTLE_FOG_CURVE_ONLY)

#endif  // SRC_GAMES_TWATTILA_RT_BATTLE_FOG_HLSLI_
