/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Private ray tracing shader (ray_tracing.hpp), not a game replacement registration: ray-traced sun shadows into
// Unreal's light attenuation before the sun's deferred light draw. They take the place of the game's shadow maps on every
// surface, and in the light through leaves: a ray of a leaf's shaded side starts past the leaf (dlaa_helper/
// rt_sun_pixel.hlsli) [NV: RTXCR samples/pathtracer/shaders/subsurface.hlsli:112-121, 215-224: a shadow ray from where the
// light enters on the far side]. The light function and per-object channel stays.
// [OURS: light through skin, wax, hair and eyes keeps the game's shadow maps: they hold how much of the body the light
// crosses; the helper sends no point where it enters a thick body, so a ray would only meet the body itself.]
// [OURS: where the game fades to its baked shadows with the distance, the darker of those and the rays: the rays' scene
// lacks some casters (particles, masks it can not read).]
#include "./sun_attenuation.hlsli"

Texture2D<float> visibility : register(t4);  // traced, 1 lit (the render pixels)

static const uint TWO_SIDED_FOLIAGE = 6u;  // Unreal 4.23's shading model

float4 main(float4 position : SV_Position) : SV_Target {
  const int3 pixel = int3(position.xy, 0);
  SunShadowing sun = ReadSunShadowing(pixel);
  sun.surface = min(sun.baked, visibility.Load(pixel));
  if (sun.shading_model == TWO_SIDED_FOLIAGE) {
    sun.transmission = sun.surface;
    sun.object_transmission = sun.surface;
  }
  return WriteSunShadowing(sun);
}
