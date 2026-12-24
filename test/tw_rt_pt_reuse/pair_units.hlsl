/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The pair passes' own functions on their own, one unit a build (pairs.hpp).
#include "../../src/games/twattila/dlaa_helper/rt_pt_pair.hlsli"

cbuffer PairUnits : register(b0, space9) {
  uint2 unit_size;
  uint unit_frame;
  uint unit_padding;
};
RWStructuredBuffer<uint> pair_counts : register(u200);
RWStructuredBuffer<uint4> pair_rows : register(u201);
#if defined(PAIR_PARTS_TIME)
RWStructuredBuffer<float4> pt_restcv_rows : register(u202);  // rt_pt_pair_temporal.hlsl's
#endif

#if defined(PAIR_PARTS)
float ShineShare(RAB_Surface surface, RTXDI_PTReservoir path) {
  if (!PtShines(surface) || !(path.weightSum > 0.f)) return 0.f;
  float3 matte;
  float3 shine;
  float3 direction;
  bool mirrored;
  PtSplit(surface, PtLobesOf(surface), path, 1.f, matte, shine, direction, mirrored);
  return shine.g;
}
#endif

#if defined(PAIR_BITS)
// The three switches of the pictures' transform over 4,096 frames.
[numthreads(64, 1, 1)]
void main(uint thread : SV_DispatchThreadID) {
  const uint random = PtPairRandom(unit_size, unit_frame + thread);
  [unroll]
  for (uint bit = 0u; bit < 3u; ++bit) InterlockedAdd(pair_counts[bit], (random >> (29u + bit)) & 1u);
}
#else
[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
#if defined(PAIR_THERE_AND_BACK)
  // Of all partners on a picture of unit_size: [0] those whose partner is not the pixel again, [1] all, [2] those past its edge.
  if (any(pixel >= unit_size)) return;
  const PtPairTransform transform = PtPairTransformOf(PtPairRandom(unit_size, unit_frame), unit_size);
  uint3 counts = 0u;
  [loop]
  for (uint index = 0u; index < PT_PARTNERS; ++index) {
    int2 partner = PtPartner(transform, pixel, index);
#if defined(PAIR_MIRRORED)
    partner = select(partner < 0, -partner, partner);
    partner = select(partner >= int2(unit_size), 2 * int2(unit_size) - partner - 1, partner);
#endif
    if (any(partner < 0) || any(partner >= int2(unit_size))) {
      ++counts.z;
      continue;
    }
    counts += uint3(any(PtPartner(transform, uint2(partner), index) != int2(pixel)) ? 1u : 0u, 1u, 0u);
  }
  InterlockedAdd(pair_counts[0], counts.x);
  InterlockedAdd(pair_counts[1], counts.y);
  InterlockedAdd(pair_counts[2], counts.z);
#else
  const uint2 size = uint2(bounce_width, bounce_height);
  if (any(pixel >= size)) return;
  const uint first = pixel.y * bounce_width + pixel.x;
  const uint random_bits = PtPairRandom(size, g_Const.runtime.frameIndex);
#if defined(PAIR_NUMBERS)
  // The pick's own random numbers and the frame's transform.
  RTXDI_RandomSamplerState random = RTXDI_InitRandomSampler(pixel, g_Const.runtime.frameIndex, RTXDI_PT_SPATIAL_RESAMPLING_RANDOM_SEED);
  uint4 numbers;
  [unroll]
  for (uint number = 0u; number < 4u; ++number) numbers[number] = asuint(RTXDI_GetNextRandom(random));
  pair_rows[first * 2u] = numbers;
  pair_rows[first * 2u + 1u] = uint4(random_bits, RAB_IsSurfaceValid(RAB_GetGBufferSurface(int2(pixel), false)) ? 1u : 0u, 0u, 0u);
#elif defined(PAIR_COLOURS)
  // The base colour of the pixel's light.
  pair_rows[first] = uint4(asuint(PtLobeColour(RAB_GetGBufferSurface(int2(pixel), false))), 0u);
#elif defined(PAIR_RATES)
  // What the ratio of two surfaces is made of, written here on its own: the base colour and, where the surface shines, the lobe's strength at
  // the view's own angle x its mean weight.
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  float3 rate = PtLobeColour(surface);
#if !defined(PT_MATTE)
  if (any(surface.specular_f0 > 0.f)) {
    const float n_dot_v = saturate(dot(surface.normal, surface.view_direction));
    const float alpha = surface.roughness * surface.roughness;
    float3 strength = MaterialShineFresnel(surface.specular_f0, n_dot_v);
    if (surface.roughness >= 0.04f) strength *= MaterialShineBounces(alpha, n_dot_v, surface.specular_f0) * LobeMeanWeight(n_dot_v, alpha);
    rate += strength;
  }
#endif
  pair_rows[first] = uint4(asuint(rate), 0u);
#elif defined(PAIR_PARTS)
  // The shine's share of the light four paths bring, in green (the shine's tiles are grey): a row a partner, x its path where it lies, y this
  // pixel's path there, z the partner's here. PAIR_PARTS_TIME: one row, last frame's pixel as the partner. w of the rows: this pixel's own
  // path here, 1 where the surface shines, 1 where it has a base colour.
  const RTXDI_ReservoirBufferParameters buffer = g_Const.restirPT.reservoirBuffer;
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  float4 rows[3] = {(float4)0.f, float4(0.f, 0.f, 0.f, PtShines(surface) ? 1.f : 0.f), float4(0.f, 0.f, 0.f, surface.albedo.g > 0.f ? 1.f : 0.f)};
  if (RAB_IsSurfaceValid(surface)) {
#if defined(PAIR_PARTS_TIME)
    // The new paths where the pass over time leaves them alone: NVIDIA's copy for the decorrelation.
    const RTXDI_PTReservoir own = RTXDI_LoadPTReservoir(buffer, pixel, g_Const.restirPT.bufferIndices.initialPathTracerPreservedBufferIndex);
    const float4 place = pt_restcv_rows[first * 4u + 2u];
    if (place.w == 1.f) {
      const RAB_Surface other_surface = RAB_GetGBufferSurface(int2(place.xy), true);
      const RTXDI_PTReservoir other = RTXDI_LoadPTReservoir(buffer, uint2(place.xy), g_Const.restirPT.bufferIndices.temporalResamplingInputBufferIndex);
      rows[0].xyz = float3(ShineShare(other_surface, other), ShineShare(other_surface, own), ShineShare(surface, other));
    }
#else
    const uint input = g_Const.restirPT.bufferIndices.spatialResamplingInputBufferIndex;
    const RTXDI_PTReservoir own = RTXDI_LoadPTReservoir(buffer, pixel, input);
    const PtPairTransform transform = PtPairTransformOf(random_bits, size);
    [loop]
    for (uint index = 0u; index < 3u; ++index) {
      const int2 partner = PtPartner(transform, pixel, index);
      RAB_Surface other_surface;
      if (!PtPairCounts(surface, partner, size, other_surface)) continue;
      const RTXDI_PTReservoir other = RTXDI_LoadPTReservoir(buffer, uint2(partner), input);
      rows[index].xyz = float3(ShineShare(other_surface, other), ShineShare(other_surface, own), ShineShare(surface, other));
    }
#endif
    rows[0].w = ShineShare(surface, own);
  }
  [unroll]
  for (uint row = 0u; row < 3u; ++row) pair_rows[first * 3u + row] = asuint(rows[row]);
#elif defined(PAIR_MOVE_BACK)
  // The pixel's own path moved to each partner here, against what the partner's slot holds: x 1 where the pair counts, y the
  // largest relative difference, z 1 where every bit is the same, w 1 where the move brings light.
  const RTXDI_ReservoirBufferParameters buffer = g_Const.restirPT.reservoirBuffer;
  const uint input = g_Const.restirPT.bufferIndices.spatialResamplingInputBufferIndex;
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  const PtPairTransform transform = PtPairTransformOf(random_bits, size);
  [loop]
  for (uint index = 0u; index < PT_PARTNERS; ++index) {
    uint4 row = 0u;
    const int2 partner = PtPartner(transform, pixel, index);
    RAB_Surface other;
    if (RAB_IsSurfaceValid(surface) && PtPairCounts(surface, partner, size, other)) {
      const PtPairSlot mine = PtMovePath(RTXDI_LoadPTReservoir(buffer, pixel, input), surface, other);
      uint slot = RTXDI_ReservoirPositionToPointer(buffer, uint2(partner), 0u) * PT_PARTNERS + index;
#if defined(PAIR_NEXT_SLOT)
      ++slot;
#endif
      const PtPairSlot theirs = pt_pair_slots[slot];
      const float3 apart = abs(mine.target - theirs.target) / max(max(abs(mine.target), abs(theirs.target)), 1.0e-20f);
      const float2 a = float2(mine.jacobian, mine.partial_jacobian);
      const float2 b = float2(theirs.jacobian, theirs.partial_jacobian);
      const float2 others = abs(a - b) / max(max(abs(a), abs(b)), 1.0e-20f);
      const bool same = all(asuint(mine.target) == asuint(theirs.target)) && all(asuint(a) == asuint(b));
      row = uint4(1u, asuint(same ? 0.f : max(max(apart.x, max(apart.y, apart.z)), max(others.x, others.y))), same ? 1u : 0u, any(mine.target > 0.f) ? 1u : 0u);
    }
    pair_rows[first * PT_PARTNERS + index] = row;
  }
#endif
#endif
}
#endif
