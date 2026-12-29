/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The colour of the ground under the horizon for the helper's reflections without a ray of their own (Reflections on Rough Surfaces): the mean
// of the sunlit map the game mixes into its environment there (ssr_environment.hlsli), over 8 x 8 places, into the sun texture's texel 14, w 1
// (0 where the pass has no such map: the sky alone).
// Bound as in the game's reflection pass: its b1 at b2, its map (its t5) at t6 [NV for a ground colour in the sky: Donut sky.hlsli:35-37]
// [OURS OP-661: the map's mean, not the pixel's own place: the helper has no such map and the lobe is wide].
#include "./ssr_environment.hlsli"

static const uint GROUND_COLOUR_TEXEL = 14u;  // dlaa_helper/rt_path.hlsli
static const uint PLACES = 8u;

RWTexture2D<float4> sun : register(u0);

[numthreads(1, 1, 1)]
void main()
{
  uint2 size;
  uint levels;
  t_terrain.GetDimensions(0u, size.x, size.y, levels);
  const float there = (size.x != 0u) ? 1.f : 0.f;
  const uint level = max(levels, 4u) - 4u;  // 8 texels on the longer side, if the map has all its levels
  // That level's own size: on the shorter side of a map that is not square it has fewer than 8, and a Load outside gives 0.
  t_terrain.GetDimensions(level, size.x, size.y, levels);
  float3 sum = 0.f;
  for (uint place = 0u; place < PLACES * PLACES; ++place) {
    const uint2 texel = uint2((float2(place % PLACES, place / PLACES) + 0.5f) / PLACES * float2(size));
    sum += SunlitMap(t_terrain.Load(int3(texel, level)).rgb);  // squared before the mean
  }
  sun[uint2(GROUND_COLOUR_TEXEL, 0u)] = float4(sum / (PLACES * PLACES), there);
}
