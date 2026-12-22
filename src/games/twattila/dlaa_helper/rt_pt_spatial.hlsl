/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The unified mode's ReSTIR PT module, the spatial pass: each pixel's path and those of its neighbours as one reservoir
// (R-1865 step P-0, b_u3d_1215 section 13). RTXDI-Library 3.2 (NVIDIA RTX SDKs License;
// build\downloads) over our bridge, written from RTXDI FullSample's pass. This software contains source code provided by
// NVIDIA Corporation.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/SpatialResampling.hlsl:29-80.
// Not there: the checkerboard and the primary surface replacement ([OURS] 28). As in the temporal pass every thread of a group
// goes through to the store: the firefly test's barriers wait for all. With PT_MATCHED (Matched ReSTIR Neighbours) the
// neighbours are rt_pt_select.hlsl's.
#include "./rt_rtxdi_pt_bridge.hlsli"
#include "./rt_pt_boiling.hlsli"
#include "Rtxdi/PT/Decorrelation.hlsli"
#include "Rtxdi/PT/DuplicationMap.hlsli"
#include "Rtxdi/Utils/Checkerboard.hlsli"  // before the resampling, which calls it without an include of its own
#include "Rtxdi/PT/SpatialResampling.hlsli"
#include "Rtxdi/Utils/RandomSamplerPerPassSeeds.hlsli"

[numthreads(RTXDI_BOILING_FILTER_GROUP_SIZE, RTXDI_BOILING_FILTER_GROUP_SIZE, 1)]
void main(uint2 pixel : SV_DispatchThreadID, uint2 local_index : SV_GroupThreadID) {
  RTXDI_PTSpatialResamplingRuntimeParameters parameters = RTXDI_EmptyPTSpatialResamplingRuntimeParameters();
  parameters.pixelPosition = pixel;
  parameters.reservoirPosition = pixel;
  parameters.viewportSize = uint2(width, height);
  PT_SET_EYES(parameters)
  RAB_PathTracerUserData user_data = (RAB_PathTracerUserData)0;
  bool took_neighbour = false;
  RTXDI_PTReservoir reservoir = RTXDI_PTSpatialResampling(
      parameters, g_Const.restirPT.spatialResampling, g_Const.restirPT.hybridShift, g_Const.restirPT.reconnection,
      g_Const.restirPT.reservoirBuffer, g_Const.restirPT.bufferIndices, g_Const.runtime,
      RTXDI_InitRandomSampler(pixel, g_Const.runtime.frameIndex, RTXDI_PT_SPATIAL_RESAMPLING_RANDOM_SEED), took_neighbour, user_data);
#if !defined(MUTANT_KEEP_AGE)
  // A neighbour's path is not stagnant here: its age counts the frames this pixel has shown it.
  if (took_neighbour && !g_Const.restirPT.temporalResampling.enableAgeBasedRejection) reservoir.age = 0;
#endif
  if (RTXDI_PTNeedsDuplicationInputs(g_Const.restirPT.bufferIndices.spatialResamplingOutputBufferIndex, g_Const.restirPT)) {
    RTXDI_PTStoreDuplicationInputs(pixel, reservoir);
  }
  RTXDI_PTDetectDecorrelationFireflies(local_index, reservoir, g_Const.restirPT.decorrelation, g_Const.restirPT.bufferIndices);
  RTXDI_StorePTReservoir(reservoir, g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.spatialResamplingOutputBufferIndex);
}
