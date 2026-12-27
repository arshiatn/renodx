/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The ReSTIR PT module: the reuse passes' tests that sum over a group of 8 x 8 pixels, behind passes that have none (PT_RAYGEN in rt_pt_temporal.hlsl
// and rt_pt_spatial.hlsl). RTXDI-Library 3.2's boiling filter on what the temporal pass left; with PT_FIREFLIES its firefly test on what the
// spatial pass left (NVIDIA RTX SDKs License; build\downloads). This software contains source code provided by NVIDIA Corporation.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/TemporalResampling.hlsl:95-102, SpatialResampling.hlsl:74.
// [OURS OP-591: a pass of their own. NVIDIA's ray generation form goes without both tests, "because it requires shared memory" (TemporalResampling.hlsl:20-24);
// here neither is lost. What they weigh is stored as whole floats (spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/Reservoir.hlsli:267, :279), so the
// outcome is the compute form's to the bit.]
#include "./rt_rtxdi_pt_bridge.hlsli"
#include "./rt_pt_boiling.hlsli"
#include "Rtxdi/PT/BoilingFilter.hlsli"
#include "Rtxdi/PT/Decorrelation.hlsli"
#include "Rtxdi/PT/DuplicationMap.hlsli"

[numthreads(RTXDI_BOILING_FILTER_GROUP_SIZE, RTXDI_BOILING_FILTER_GROUP_SIZE, 1)]
void main(uint2 pixel : SV_DispatchThreadID, uint2 local_index : SV_GroupThreadID) {
#if defined(PT_FIREFLIES)
  const uint slot = g_Const.restirPT.bufferIndices.spatialResamplingOutputBufferIndex;
#else
  const uint slot = g_Const.restirPT.bufferIndices.temporalResamplingOutputBufferIndex;
#endif
  RTXDI_PackedPTReservoir stored = RTXDI_LoadPackedPTReservoir(g_Const.restirPT.reservoirBuffer, pixel, slot);
  RTXDI_PTReservoir reservoir = RTXDI_UnpackPTReservoir(stored);
#if defined(PT_FIREFLIES)
  RTXDI_PTDetectDecorrelationFireflies(local_index, reservoir, g_Const.restirPT.decorrelation, g_Const.restirPT.bufferIndices);
  if (RTXDI_GetFireflyDetected(reservoir)) {
    // The flag's bit alone comes in: a normal packed twice may lose a bit, and bits 5 and 6 are a body's point's (rt_pt_reservoir.hlsli).
    stored.Data2.w |= RTXDI_PackPTReservoir(reservoir).Data2.w;
    RTXDI_StorePackedPTReservoir(stored, g_Const.restirPT.reservoirBuffer, pixel, slot);
  }
#else
  const bool held = RTXDI_IsValidPTReservoir(reservoir);
  RTXDI_PTBoilingFilter(local_index, g_Const.restirPT.boilingFilter.boilingFilterStrength, reservoir);
  if (held && !RTXDI_IsValidPTReservoir(reservoir)) {
    if (RTXDI_PTNeedsDuplicationInputs(slot, g_Const.restirPT)) RTXDI_PTStoreDuplicationInputs(pixel, reservoir);
    RTXDI_StorePTReservoir(reservoir, g_Const.restirPT.reservoirBuffer, pixel, slot);
  }
#endif
}
