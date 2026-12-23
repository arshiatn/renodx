/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// AMD FSR Ray Regeneration's self-check (R-2413): per tile and signal what went in and what came out, summed for the host's
// judgement (rrg_d3d12.hpp), which decides whether a place is shown. [OURS: nobody can look before the release.]
// Bindings, the tiles and the RrgTile buffer: rt_rrg_constants.h. One group a tile: dispatch RRG_TILES_X x RRG_TILES_Y
// groups at every size; RRG_CHECK_FIRST writes every tile new, a later frame adds to it. A pixel counts for a signal when
// it lies inside the depth bounds and carries it (REFLECT with both: material type 0 the light, RRG_MATERIAL_LIGHT_LEFT_OUT the
// occlusion).
// Build (build.ps1): dxc -T cs_6_5 -E main -O3 -Vn RT_RRG_CHECK.
#include "./rt_rrg.hlsli"

static const uint OCCLUSIONS = RRG_SIGNAL_AMBIENT_OCCLUSION | RRG_SIGNAL_SPECULAR_OCCLUSION;
static const uint FIRST_SIGNALS =
    RRG_SIGNAL_DOMINANT_LIGHT | RRG_SIGNAL_DIRECT_DIFFUSE | RRG_SIGNAL_INDIRECT_DIFFUSE | RRG_SIGNAL_INDIRECT_SPECULAR;
static const uint SECOND_SIGNALS = OCCLUSIONS | RRG_SIGNAL_DIRECT_SPECULAR;
static const uint THREADS = 8u;  // a group's side

Texture2D<float4> denoised_first : register(t40);
Texture2D<float4> denoised_second : register(t41);
Texture2D<float4> packed_first : register(t42);
Texture2D<float4> packed_second : register(t43);
Texture2D<float> packed_depth : register(t44);
Texture2D<float4> packed_normals : register(t46);
RWStructuredBuffer<RrgTile> tiles : register(u0);

groupshared RrgTile thread_sums[2][THREADS * THREADS];

// One pixel of a signal into its thread's sum: the light's mean of rgb, else r alone, whatever the others hold.
void Count(float3 input, float3 output, bool light, inout RrgTile sum) {
  const bool finite = light ? all(isfinite(output)) : isfinite(output.r);
  sum.input_sum += light ? dot(input, 1.f / 3.f) : input.r;
  if (finite) {
    sum.output_sum += light ? dot(output, 1.f / 3.f) : output.r;
  } else {
    ++sum.not_finite;
  }
  ++sum.pixels;
}

[numthreads(THREADS, THREADS, 1)]
void main(uint3 tile : SV_GroupID, uint3 thread : SV_GroupThreadID, uint index : SV_GroupIndex) {
  const uint2 tile_size = (rrg.size + uint2(RRG_TILES_X, RRG_TILES_Y) - 1u) / uint2(RRG_TILES_X, RRG_TILES_Y);
  const uint2 first_pixel = tile.xy * tile_size;
  const uint2 end = min(first_pixel + tile_size, rrg.size);
  const bool sun = (rrg.signals & RRG_SIGNAL_DOMINANT_LIGHT) != 0u;
  const bool second_light = (rrg.signals & RRG_SIGNAL_DIRECT_SPECULAR) != 0u;
  const bool both_reflections = (rrg.signals & RRG_SIGNAL_INDIRECT_SPECULAR) != 0u && (rrg.signals & RRG_SIGNAL_SPECULAR_OCCLUSION) != 0u;
  RrgTile first = (RrgTile)0;
  RrgTile second = (RrgTile)0;
  [loop]
  for (uint y = first_pixel.y + thread.y; y < end.y; y += THREADS) {
    [loop]
    for (uint x = first_pixel.x + thread.x; x < end.x; x += THREADS) {
      const uint2 pixel = uint2(x, y);
      if (abs(packed_depth[pixel]) > RRG_LARGEST_DEPTH) continue;
      const bool light_left_out = round(packed_normals[pixel].a * 3.f) == float(RRG_MATERIAL_LIGHT_LEFT_OUT);
      if ((rrg.signals & FIRST_SIGNALS) != 0u && !((rrg.signals & RRG_SIGNAL_INDIRECT_SPECULAR) != 0u && light_left_out)) {
        float3 input = packed_first[pixel].rgb;
        if (sun) input.r = (input.r >= RRG_FAR) ? 1.f : 0.f;
        Count(input, denoised_first[pixel].rgb, !sun, first);
      }
      if ((rrg.signals & SECOND_SIGNALS) != 0u && (!both_reflections || light_left_out)) {
        // A checkerboard's pair counts its traced pixel twice.
        const uint2 packed_at = uint2(((rrg.flags & RRG_CHECKERBOARD) != 0u) ? (x >> 1u) : x, y);
        Count(packed_second[packed_at].rgb, denoised_second[pixel].rgb, second_light, second);
      }
    }
  }
  thread_sums[0][index] = first;
  thread_sums[1][index] = second;
  GroupMemoryBarrierWithGroupSync();
  if (index > 1u) return;
  // Two threads end it, one a signal.
  const uint slot = index * RRG_TILES + tile.y * RRG_TILES_X + tile.x;
  RrgTile total = (RrgTile)0;
  if ((rrg.flags & RRG_CHECK_FIRST) == 0u) total = tiles[slot];
  [loop]
  for (uint part = 0u; part < THREADS * THREADS; ++part) {
    total.input_sum += thread_sums[index][part].input_sum;
    total.output_sum += thread_sums[index][part].output_sum;
    total.pixels += thread_sums[index][part].pixels;
    total.not_finite += thread_sums[index][part].not_finite;
  }
  tiles[slot] = total;
}
