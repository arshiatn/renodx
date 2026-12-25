/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// RTXDI-Library 3.2's boiling filter for 8 x 8 groups, at every wave size (R-1865 step P-0, R-2412): ReSTIR PT's temporal
// filter and its spatial pass's firefly test, ReSTIR GI's and DI's temporal filters all call RTXDI_BoilingFilterInternal.
// Include it before the library's PT, GI and DI headers, which then find the function below under that name. NVIDIA's callers
// ask no wave size [NV: RTXDI FullSample DI\TemporalResampling.hlsl:75-80, GI\TemporalResampling.hlsl:58-63; RTXPT
// RTXDI\TemporalResampling.hlsl:90-95], so none of ours skips it. (NVIDIA RTX SDKs License; build\downloads: the
// library's headers are not part of this file. This software contains source code provided by NVIDIA Corporation.)
// [OURS OP-008: a form below 32 lanes] NVIDIA's function sizes its two arrays for waves of 32 lanes or more and writes slot thread / lanes
// (spec:rtxdi-lib@b67f61c:Include/Rtxdi/Utils/BoilingFilter.hlsli:18-21, :42), past their end on narrower ones (Intel at 8
// or 16, WARP at 4), and compute shader 6.5 has no way to ask for a wave size. NVIDIA pins such shaders elsewhere by
// [WaveSize(32)] [NV: RTXMG rtxmg/utils/wave_size.hlsli:16-22; Falcor 2 parallel_reduction.slang:139]: shader model 6.6, and
// refused where a card's range has no 32. A ray query is promised from 6.5 on, so a form for the others is needed anyway. There
// each thread keeps its weight in a slot of its own and sums the group's: the same mean of the weights that are not 0, the same
// threshold (:34, :71).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_BOILING_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_BOILING_HLSLI_

#define RTXDI_ENABLE_BOILING_FILTER
#define RTXDI_BOILING_FILTER_GROUP_SIZE 8
#include "Rtxdi/Utils/BoilingFilter.hlsli"

groupshared float pt_boil_weights[RTXDI_BOILING_FILTER_GROUP_SIZE * RTXDI_BOILING_FILTER_GROUP_SIZE];

bool PtBoilingFilter(uint2 local_index, float strength, float weight) {
#if !defined(CONTROL_BOIL_NARROW)  // tests: the narrow waves' form on every card
  if (WaveGetLaneCount() >= RTXDI_BOILING_FILTER_MIN_LANE_COUNT) return RTXDI_BoilingFilterInternal(local_index, strength, weight);
#endif
  pt_boil_weights[local_index.x + local_index.y * RTXDI_BOILING_FILTER_GROUP_SIZE] = weight;
  GroupMemoryBarrierWithGroupSync();
  float sum = 0.f;
  float count = 0.f;
  [loop]
  for (uint slot = 0u; slot < RTXDI_BOILING_FILTER_GROUP_SIZE * RTXDI_BOILING_FILTER_GROUP_SIZE; ++slot) {
    sum += pt_boil_weights[slot];
    count += (pt_boil_weights[slot] > 0.f) ? 1.f : 0.f;
  }
  return weight > sum / max(count, 1.f) * (10.f / clamp(strength, 1.0e-6f, 1.f) - 9.f);
}
#define RTXDI_BoilingFilterInternal PtBoilingFilter

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_BOILING_HLSLI_
