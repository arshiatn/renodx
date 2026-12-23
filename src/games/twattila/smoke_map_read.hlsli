/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_SMOKE_MAP_READ_HLSLI_
#define SRC_GAMES_TWATTILA_SMOKE_MAP_READ_HLSLI_

// How the smoke's nested maps are read (smoke_map.hlsli says what they hold), for the sun shaders' occlusion
// (smoke_map_apply, D3D11) and the ray-traced fog (dlaa_helper/rt_smoke_map.hlsli, D3D12): shader models 5.0 to 6.9, no
// registers; the includer writes SmokeViewOf.
#define SMOKE_MAPS 4u

struct SmokeView
{
  float3 right;       // across the sun's rays
  float radius;       // metres: half the map's width and depth (0: the sun is down, or no smoke)
  float3 up;
  float texel;        // metres
  float3 toward_sun;
  float start;        // the map's end nearest the sun, along toward_sun
  float2 corner;      // its first texel's edge along right and up
  float2 padding;
};

uint SmokeLayer(uint map, uint slice, uint slices)
{
  return 1u + map * (slices / 2u) + slice / 2u;
}

SmokeView SmokeViewOf(uint map);  // the includer's

#ifndef SMOKE_FIRST_MAP  // tests only: the finer maps before it skipped, each map proven alone
#define SMOKE_FIRST_MAP 0u
#endif

// What the smoke of one map lets through to `at` (0..1 across it, 0..1 away from the sun) [NVIDIA: Particle Shadow
// Mapping, "Step 4: Sample from PSM": two bilinear reads, blended between the slices].
float SmokeSliceLight(Texture2DArray<float2> map, SamplerState linear_clamp, uint index, uint slices, float3 at)
{
  // A slice holds the light behind all of its puffs: right at its far edge [OURS OP-174: the slides blend between the slices, but
  // don't say where in a slice its light belongs; at the slice's middle the shade starts half a slice too near the sun].
  const float slice = clamp(at.z * float(slices) - 1.f, 0.f, float(slices) - 1.f);
  const uint nearer = min(uint(slice), slices - 2u);
  const float2 first = map.SampleLevel(linear_clamp, float3(at.xy, float(SmokeLayer(index, nearer, slices))), 0.f);
  // An even slice shares its layer with the next one: one read.
  const float light = ((nearer & 1u) == 0u) ? first.x : first.y;
  float next = first.y;
  [branch]
  if ((nearer & 1u) != 0u) next = map.SampleLevel(linear_clamp, float3(at.xy, float(SmokeLayer(index, nearer + 1u, slices))), 0.f).x;
  return lerp(light, next, slice - float(nearer));
}

// The share of the sun's light the smoke lets through to `position`: the finest map that holds it, blended over its outer
// tenth into the next [NVIDIA: Donut deferred_lighting_cs.hlsl:103-123, shadows.hlsli:58-62]; the same tenth at the end
// nearest the sun, where these maps end and Donut's go on. Outside all of them: lit.
float SmokeMapLight(Texture2DArray<float2> map, SamplerState linear_clamp, uint slices, float3 position)
{
  float2 combined = 0.f;
  [loop]
  for (uint index = SMOKE_FIRST_MAP; index < SMOKE_MAPS && combined.y < 1.f; ++index) {
    const SmokeView smoke = SmokeViewOf(index);
    if (smoke.radius == 0.f) break;
    const float width = 2.f * smoke.radius;
    const float3 at = float3((float2(dot(position, smoke.right), dot(position, smoke.up)) - smoke.corner) / width,
                             (smoke.start - dot(position, smoke.toward_sun)) / width);
    const float2 across = saturate((0.5f - abs(at.xy - 0.5f)) * 20.f);
    const float fade = across.x * across.y * saturate(at.z * 10.f) * saturate((1.f - at.z) * 10.f);
    if (fade > 0.f) {
      combined = saturate(combined + float2(SmokeSliceLight(map, linear_clamp, index, slices, at) * fade, fade) * (1.0001f - combined.y));
    }
  }
  return saturate(combined.x + 1.f - combined.y);
}

#endif  // SRC_GAMES_TWATTILA_SMOKE_MAP_READ_HLSLI_
