/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A smoke card's light toward the start of a ray (rt_smoke_rays.hlsli SMOKE_LIT), as the game's pixel shader lights it (vfx00
// 0xACE33D5D): the sun, the sky, the torches at RTX Remix's level
// (../rt_smoke_light.hlsli SMOKE_TORCH_LEVEL), or the particle's own light in their place. The shares of the sun's and the torches'
// light that arrive at a place: the smoke's store (rt_smoke_light.hlsli), as the smoke in view reads them. rt_path.hlsli includes this
// after ThroughFog.
// The sun and the sky light a card the same from every side, so a puff has one light in a mirror, in the Light Bounce and for every receiver of
// a reservoir's sample [NV: RTX Remix a437ee8 resolve.slangh:158-176 hands over the card's normal, but her light at a place
// (volume_lighting.slangh:363 getIrradiance, spherical_harmonics.slangh:76-81) asks none; her sky goes into the same store,
// environment_light.slangh:34-75]. Its strength is the mean over all sides, what evenly scattering smoke sends on [NV: Falcor 2 897e642
// isotropic_phase_function.slang:7-24, 1 / (4 pi); dx12_forest_ray_tracing 86e32b7 renderer/fog_common.h:170, :395 lights its fog by the sky's
// mean]; Remix's is 3.5 times that, 0.282 of the light from all sides, which the torches have here (SMOKE_TORCH_LEVEL). In view the game takes
// the sky at the camera's axis, or by the normals of a picture that has them (vfx00 :247, :611-615).
// [OURS OP-639: the sky is the game's six colours, and nothing shades it, past the store's sides neither, as on the smoke in view. Remix sends a
// ray for hers, which is off by default and then holds only what lies above the horizon, and has nothing past the sides (:364); the forest sends
// none and dims hers by up to .35 where the sun is shaded (fog_common.h:375).]
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SMOKE_LIT_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SMOKE_LIT_HLSLI_

#include "./rt_smoke_light.hlsli"

// rt_camera.hlsli smoke_store (rt_d3d12.hpp SmokeStoreWord): bit 0 the set this frame wrote; the upper half: the torches' level on
// smoke x Torch Glow, a half.
static const uint SMOKE_STORE_SUN = 2u;        // the sun's share is in it
static const uint SMOKE_STORE_TORCHES = 4u;    // the torches' share is in it; without the grid below: real torches, their whole light
static const uint SMOKE_STORE_GRID = 8u;       // the torches' grid is this frame's
static const uint SMOKE_STORE_SUN_ALONE = 16u;  // its arrays hold the sun alone
// (bit 5: SMOKE_STORE_BOXES, rt_camera.hlsli, SmokeOnWay's.)
// Bits 6 to 15: VFX Brightness (Flame, Dust, Clouds & Smoke), which multiplies both colours of a picture in view too: how far its half lies
// past 1's, in steps of eight.
static const uint SMOKE_STORE_BRIGHTNESS_SHIFT = 6u;
static const uint SMOKE_STORE_BRIGHTNESS = 1023u;
static const float SMOKE_STORE_RANGE = 800.f;  // dlaa_bridge.h RT_VOLUME_RANGE

// The camera's near plane, as dlaa_bridge.h VolumeNear (the store's cells begin there).
float SmokeStoreNear() {
  const float axis = dot(view_projection[3].xyz, view_projection[3].xyz);
  const float slope = dot(view_projection[2].xyz, view_projection[3].xyz) / max(axis, 1e-20f);
  const float offset = view_projection[2].w - slope * view_projection[3].w;
  const float near = (offset > 0.f && slope < 1.f) ? offset / (1.f - slope) : (offset < 0.f && slope > 0.f) ? -offset / slope : 0.f;
  return (near < SMOKE_STORE_RANGE) ? near : 0.f;
}

// Whether the store holds real torches: their whole light, no share of it.
bool SmokeTorchesReal() { return (smoke_store & (SMOKE_STORE_TORCHES | SMOKE_STORE_GRID)) == SMOKE_STORE_TORCHES; }

// x: the share of the torches' light that arrives at `place`, y: the sun's; moved up to 2.5 cells each way across, as smoke that a RAY
// meets [NV: RTXDI remix branch volume_lighting.slangh:284-303, :339-341; the smoke in view is drawn and reads unmoved]; outside the
// store 0 of what is in it [:343-364]. What the store does not hold arrives whole, as on the smoke in view.
// Without the move in Validate (rt_path.hlsli smoke_still).
// `torches`: with real torches their whole light there, in the game's unit without the smoke's level, and x is 1; else 0.
float2 SmokeShares(float3 place, out float3 torches) {
  torches = 0.f;
  const bool sun_stored = (smoke_store & SMOKE_STORE_SUN) != 0u;
  const bool torches_stored = (smoke_store & SMOKE_STORE_TORCHES) != 0u;
  if (!sun_stored && !torches_stored) return 1.f;
  uint3 cells;
  smoke_light_read[0].GetDimensions(cells.x, cells.y, cells.z);
  float3 at = SmokeCellOf(place, view_projection[0], view_projection[1], view_projection[3], SmokeStoreNear(), SMOKE_STORE_RANGE);
  if (any(at <= 0.f) || any(at >= 1.f)) return float2(torches_stored ? 0.f : 1.f, sun_stored ? 0.f : 1.f);
  // Held at the edge as the smoke in view is. [NV: the fog march, volume_composite_helpers.slangh:160, holds it too; her particles' own
  // look-up moves first and gives 0 to what came to lie on the edge, volume_lighting.slangh:340-347: darker in the last 2.5 cells. One
  // rule for a puff and its mirror picture.]
  if (!smoke_still) at.xy = saturate(at.xy + ((float2)(Pcg4d(uint4(asuint(place), frame)).xy >> 8u) * exp2(-24.f) - 0.5f) * 5.f / (float2)cells.xy);
  float2 samples;  // the torches' light without shadows; how much of the cell's sun rays counted (a point under the ground does not)
  const float4 stored = SmokeStoredAt(smoke_store & 1u, at, (float)cells.z, samples);
  const float2 sun_sums = ((smoke_store & SMOKE_STORE_SUN_ALONE) != 0u) ? stored.rg : float2(stored.a, samples.y);
  const bool real_torches = SmokeTorchesReal();
  if (real_torches && samples.x > 1e-3f) torches = SmokeStoredColour(stored.rgb) / (samples.x * SMOKE_REAL_UNIT);  // the mean over the frames that had a sample
  return float2((!real_torches && torches_stored && samples.x > 1e-3f) ? saturate(stored.r / samples.x) : 1.f,
                (sun_stored && sun_sums.y > 1e-3f) ? saturate(sun_sums.x / sun_sums.y) : 1.f);
}

// Every torch of the place's piece of ground, at the place itself, without shadows: the sum the smoke in view makes
// (../rt_smoke_light.hlsli SmokeTorchesAt), out of the buffers its table is copied from.
float3 SmokeTorchesAt(float3 place) {
  float3 light = 0.f;
#if defined(PATH_REGIR)
  if ((smoke_store & SMOKE_STORE_GRID) == 0u) return 0.f;
  // rt_light_list.hpp TorchGridCorner, in whole cells.
  const float2 ground = floor(GlobalPlace(place).xz / TORCH_GRID_CELL) - floor(eye.xz / TORCH_GRID_CELL) + (float)(TORCH_GRID_CELLS / 2u);
  if (any(ground < 0.f) || any(ground >= (float)TORCH_GRID_CELLS)) return 0.f;
  const uint cell = (uint)ground.y * TORCH_GRID_CELLS + (uint)ground.x;
  const uint end = torch_grid_starts[cell + 1u];
  [loop]
  for (uint entry = torch_grid_starts[cell]; entry < end; ++entry) {
    const ListedLight torch = ListedLightOf(torch_grid_torches[entry], false);
    light += torch.colour * TorchFalloff(torch, distance(torch.place.xyz, place));
  }
#endif
  return light;
}

float3 SmokeLit(float3 origin, float3 direction, float along, SmokeWords smoke, float3 base, float3 glowing, float density) {
  const float3 place = origin + direction * along;
  float3 lit = 0.f;
  if (smoke.own_light < 1.f) {
    float3 torches;
    const float2 shares = SmokeShares(place, torches);
    const float4 sun_light = sun[uint2(SUN_LIGHT_TEXEL, 0)];
    lit = sun_light.rgb * (smoke.sun * shares.y) + OpenSkyMean();
    if (shares.x > 0.f) {
      if (!SmokeTorchesReal()) torches = SmokeTorchesAt(place);
      lit += torches * (shares.x * f16tof32(smoke_store >> 16u) * ((sun_light.w > 0.f) ? sun_light.w : 1.f));
    }
  }
  const float brightness = f16tof32(0x3C00u + ((smoke_store >> SMOKE_STORE_BRIGHTNESS_SHIFT) & SMOKE_STORE_BRIGHTNESS) * 8u);
  const float3 light = (base * lerp(lit, smoke.own_light, saturate(smoke.own_light)) + glowing) * brightness;
  // Each card through the fog at its own distance [NV: Remix resolve.slangh:1220, :1277]. The fog between lies over the card too: its own light
  // by what the card blocks, or a white scene darkens [NV: her Godot fork 49a825d raytracing_closest_hit_common_inc.glsl:855, :880].
  return ThroughFogOver(light, density, origin, place);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SMOKE_LIT_HLSLI_
