/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SMOKE_MAP_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SMOKE_MAP_HLSLI_

// The sun through smoke at a point of the fog, read from the add-on's nested maps (../smoke_map.hpp) in place of a ray
// through every particle: the fog asks at millions of places in the air, and one map answers them all [NVIDIA: Particle
// Shadow Mapping, Bavoil and Jansen, GDC 2013: "Per-Voxel Shadows"]. By rays the same product
// (rt_scene.hlsli SmokeTransmittance) looks at 92 to 300 particles a ray where all stands in smoke.
#include "./rt_scene.hlsli"

Texture2DArray<float2> smoke_slices : register(t50);  // unbound: no map (another game's or an older add-on)
Texture2D<float4> smoke_views : register(t51);        // four texels a map (smoke_map_setup), places from the eye
SamplerState smoke_sampler : register(s1);            // linear, clamped

#include "../smoke_map_read.hlsli"

SmokeView SmokeViewOf(uint map) {
  const float4 right_radius = smoke_views[uint2(map * 4u, 0u)];
  const float4 up_texel = smoke_views[uint2(map * 4u + 1u, 0u)];
  const float4 sun_start = smoke_views[uint2(map * 4u + 2u, 0u)];
  SmokeView view;
  view.right = right_radius.xyz;
  view.radius = right_radius.w;
  view.up = up_texel.xyz;
  view.texel = up_texel.w;
  view.toward_sun = sun_start.xyz;
  view.start = sun_start.w;
  view.corner = smoke_views[uint2(map * 4u + 3u, 0u)].xy;
  view.padding = 0.f;
  return view;
}

// Whether the add-on sent its maps this set.
bool SmokeMapSent(out uint slices) {
  uint width_there, height_there, layers;
  smoke_slices.GetDimensions(width_there, height_there, layers);
  slices = (layers - 1u) / (SMOKE_MAPS / 2u);
  return width_there != 0u;
}

// What the smoke lets through of the sun to `at`, a place from the eye: cheap, for every step of a march [NVIDIA:
// dx12_forest_ray_tracing fog_common.h:322-330: a ray query is kept across steps, a look-up is done at each].
float SmokeMapLightAt(float3 at, uint slices) {
  return SmokeMapLight(smoke_slices, smoke_sampler, slices, at);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SMOKE_MAP_HLSLI_
