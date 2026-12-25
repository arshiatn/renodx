/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The ReSTIR PT module's neighbours in pairs, the first of two passes in the spatial pass's place (R-2560, a test arm;
// rt_pt_pair.hlsli): every pixel moves each partner's path to itself, once, for both of the pair. After NVIDIA Falcor's
// ReSTIRPathTracing (BSD-3, rt_pt_pair.hlsli's notice): which pairs count, GenerateRetraceWorkload.cs.slang:131-207; the moves,
// SpatialPrecomputeShiftBuffer.cs.slang:83-155.
#include "./rt_pt_pair.hlsli"

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  fade_pixel = pixel;
  const uint2 size = uint2(bounce_width, bounce_height);
  if (any(pixel >= size)) return;
  const RTXDI_ReservoirBufferParameters buffer = g_Const.restirPT.reservoirBuffer;
  const uint input = g_Const.restirPT.bufferIndices.spatialResamplingInputBufferIndex;
  const uint at = RTXDI_ReservoirPositionToPointer(buffer, pixel, 0u);
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  uint counts = 0u;
  float sum = 0.f;
  if (RAB_IsSurfaceValid(surface)) {
    const PtPairTransform transform = PtPairTransformOf(PtPairRandom(size, g_Const.runtime.frameIndex), size);
    sum = RTXDI_LoadPTReservoir(buffer, pixel, input).M;
    [loop]
    for (uint index = 0u; index < PT_PARTNERS; ++index) {
      const int2 partner = PtPartner(transform, pixel, index);
      RAB_Surface other;
      if (!PtPairCounts(surface, partner, size, other)) continue;
      const RTXDI_PTReservoir path = RTXDI_LoadPTReservoir(buffer, uint2(partner), input);
      counts |= 1u << index;
      sum += path.M;
      pt_pair_slots[at * PT_PARTNERS + index] = PtMovePath(path, other, surface);
    }
  }
  pt_pair_words[at] = uint2(counts, asuint(sum));
}
