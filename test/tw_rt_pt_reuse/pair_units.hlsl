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
