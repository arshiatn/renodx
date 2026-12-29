/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * PtPairTransform, PtPairFrame, PtPartner: a port of NVIDIA Falcor's PairedNeighborTransform
 * (Source/Modules/ReSTIRPathTracing/PairedNeighborTransform.slang:33-121, commit 759aad03), under its licence:
 *
 * Copyright (c) 2015-26, NVIDIA CORPORATION. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *  * Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 *  * Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *  * Neither the name of NVIDIA CORPORATION nor the names of its
 *    contributors may be used to endorse or promote products derived
 *    from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT OWNER OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

// The ReSTIR PT module's neighbours in pairs (R-2560, a test arm): each pixel has PT_PARTNERS partners (1 or 3) by Falcor's
// pictures, whose partner in turn is the pixel itself. So a pair moves each of its two paths once, to the other pixel
// (rt_pt_pair_shift.hlsl), and both pixels weigh with both moves (rt_pt_pair_spatial.hlsl). RTXDI-Library 3.2 (NVIDIA RTX SDKs
// License; build\downloads) over our bridge does the moves: PtMovePath is written from its SpatialResampling.hlsli:199-214. This
// software contains source code provided by NVIDIA Corporation.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_PAIR_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_PAIR_HLSLI_

#include "./rt_rtxdi_pt_bridge.hlsli"
#include "./rt_pt_fade_number.hlsli"
#include "Rtxdi/Utils/Checkerboard.hlsli"  // before the resampling, which calls it without an include of its own
#include "Rtxdi/PT/HybridShift.hlsli"  // first: its light sample's question keeps its name
#define RAB_GetConservativeVisibility(surface, place) PtVertexVisible(surface, place, neighborReservoir.worldNormal)
#include "Rtxdi/PT/SpatialResampling.hlsli"
#undef RAB_GetConservativeVisibility
#include "Rtxdi/Utils/RandomSamplerPerPassSeeds.hlsli"

#if !defined(PT_PARTNERS)
#define PT_PARTNERS 1
#endif

// A partner's path moved to this pixel. src: Falcor's PrecomputedShiftData (SpatialPrecomputeShiftBuffer.cs.slang:151-152).
struct PtPairSlot {
  float3 target;           // its target function here
  float jacobian;          // the move's
  float partial_jacobian;  // the moved path's own (RTXDI_PTReservoir::partialJacobian)
};
RWStructuredBuffer<PtPairSlot> pt_pair_slots : register(u152);  // PT_PARTNERS a pixel, by the reservoirs' order
RWStructuredBuffer<uint2> pt_pair_words : register(u153);       // x a bit a partner that counts, y asuint(the sum of counts, the own one's too)
// A set of Falcor's pictures: words 0 to 3 each partner's first 16-bit step, 4 to 7 its picture's size, from word 8 on the steps.
RWByteAddressBuffer pt_pair_steps : register(u154);

// One transform of the pictures for the whole frame.
struct PtPairTransform {
  uint2 offset;
  bool2 flip;
  bool transpose;
};

// src: PairedNeighborTransform.slang:42-61.
PtPairTransform PtPairTransformOf(uint random, uint2 size) {
  PtPairTransform transform;
  transform.offset = uint2((random & 0x7FFFu) % size.x, ((random >> 15) & 0x3FFFu) % size.y);
  transform.flip = bool2((random & (1u << 29)) != 0u, (random & (1u << 30)) != 0u);
  transform.transpose = (random & (1u << 31)) != 0u;
  return transform;
}

// The generator every pixel shares, seeded past the picture's corner as Falcor's (SpatialResampling.cs.slang:129): its raw 32
// bits, since a random float has only 23.
uint PtPairRandom(uint2 size, uint frame_index) {
  RTXDI_RandomSamplerState shared_random = RTXDI_InitRandomSampler(size + 1u, frame_index, RTXDI_PT_SPATIAL_RESAMPLING_RANDOM_SEED);
  return RTXDI_murmur3(shared_random);
}

// Partner `index` of `pixel`; it may lie past the picture's edge. src: PairedNeighborTransform.slang:63-112.
int2 PtPartner(PtPairTransform transform, uint2 pixel, uint index) {
#if defined(MUTANT_PAIR_ONE_WAY)
  return int2(pixel) + int2(1, 0);  // tests only: the partner's partner is another pixel
#endif
  const uint size = pt_pair_steps.Load((4u + index) * 4u);
  uint2 at = (pixel + transform.offset) % size;
#if defined(MUTANT_PAIR_FLIP_LAST)
  if (transform.transpose) at = at.yx;  // tests only: the flips after the transpose, the step's below unchanged
#endif
  at = select(transform.flip, size - 1u - at, at);
#if !defined(MUTANT_PAIR_FLIP_LAST)
  if (transform.transpose) at = at.yx;
#endif
  const uint number = pt_pair_steps.Load(index * 4u) + at.y * size + at.x;
  const uint packed = (pt_pair_steps.Load(32u + (number >> 1) * 4u) >> ((number & 1u) * 16u)) & 0xFFFFu;
  int2 step_there = int2(packed & 0xFFu, packed >> 8) - 128;
  if (transform.transpose) step_there = step_there.yx;
  return int2(pixel) + select(transform.flip, -step_there, step_there);
}

// Whether a pair counts, the same answer for both of its pixels: a partner past the edge does not (mirrored back at it, as the
// module's other neighbours are, it would be another pixel's), nor one whose surface RTXDI would not take.
bool PtPairCounts(RAB_Surface surface, int2 partner, uint2 size, out RAB_Surface other) {
  other = RAB_EmptySurface();
  if (any(partner < 0) || any(partner >= int2(size))) return false;
  other = RAB_GetGBufferSurface(partner, false);
  return IsValidNeighborSurface(g_Const.restirPT.spatialResampling, surface, other);
}

// `path` of the pixel whose surface is `from`, moved to `surface`: RTXDI's own move, the shadow ray of its joint included.
// src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/SpatialResampling.hlsli:199-214. A path without weight moves nothing
// (Falcor's Shift.slang:159).
PtPairSlot PtMovePath(RTXDI_PTReservoir path, RAB_Surface from, RAB_Surface surface) {
  PtPairSlot slot = (PtPairSlot)0;
  if (path.weightSum == 0.f) return slot;
  RTXDI_PTSpatialResamplingRuntimeParameters parameters = RTXDI_EmptyPTSpatialResamplingRuntimeParameters();
  PT_SET_EYES(parameters)
  RAB_PathTracerUserData user_data = (RAB_PathTracerUserData)0;
  RAB_PathTracerUserDataSetPathType(user_data, RTXDI_PTPathTraceInvocationType_Spatial);
  slot.target = 1.f;
  slot.jacobian = RTXDI_CalculateJacobian(RAB_GetSurfaceWorldPos(surface), RAB_GetSurfaceWorldPos(from), path.translatedWorldPosition, path.worldNormal);
  const bool joins = ShouldEvaluateSpatialReconnection(path);
  RTXDI_ComputeHybridShift(surface, path, g_Const.restirPT.hybridShift, BuildHSParams(parameters), g_Const.restirPT.reconnection, slot.target, slot.jacobian, user_data);
  if (joins) EvaluateReconnection(g_Const.restirPT.hybridShift, slot.target, surface, path);
#if defined(MUTANT_PAIR_JACOBIAN_1)
  slot.jacobian = (slot.jacobian > 0.f) ? 1.f : 0.f;  // tests only: the move as if it changed no density
#endif
  slot.partial_jacobian = path.partialJacobian;
  return slot;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_PAIR_HLSLI_
