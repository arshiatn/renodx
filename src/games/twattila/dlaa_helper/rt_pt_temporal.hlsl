/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The unified mode's ReSTIR PT module, the temporal pass: each pixel's new path and the one its surface kept last frame, as
// one reservoir (R-1865 step P-0, b_u3d_1215 section 13). RTXDI-Library 3.2's temporal resampling (NVIDIA RTX SDKs License;
// build\downloads) over our bridge, written from RTXDI FullSample's pass. This software contains source code provided by
// NVIDIA Corporation.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/TemporalResampling.hlsl:45-108.
// Not there: the checkerboard and the primary surface replacement ([OURS] 28). As in NVIDIA's pass every thread of a group
// goes through to the store: the boiling filter's barriers wait for all, and a pixel without a surface (or past the picture's
// edge, in the reservoirs' last block) gets an empty reservoir.
#if defined(PT_BODY_POINTS)
#define PT_LAST_NUMBERS  // last frame's reservoirs hold last frame's numbers of the bodies (rt_pt_reservoir.hlsli)
#if PT_BODY_POINTS == 3
#define PT_LAST_SCENE_BUILD  // rt_scene.hlsli: this pass's rays may ask last frame's scene
#endif
#endif
#include "./rt_rtxdi_pt_bridge.hlsli"
#include "./rt_pt_boiling.hlsli"
#include "Rtxdi/PT/BoilingFilter.hlsli"
#include "Rtxdi/PT/Decorrelation.hlsli"
#include "Rtxdi/PT/DuplicationMap.hlsli"
#include "Rtxdi/PT/HybridShift.hlsli"  // first: its light sample's question keeps its name
#if defined(PT_LAST_SCENE_BUILD)
#include "./rt_pt_last_scene.hlsli"
#define RTXDI_ComputeHybridShift   PtTemporalShift
#define RTXDI_FinalizePTResampling PtTemporalEnd
#endif
#define RAB_GetConservativeVisibility(surface, place) PtVertexVisible(surface, place, prevSample.worldNormal)
#include "Rtxdi/PT/TemporalResampling.hlsli"
#undef RAB_GetConservativeVisibility
#if defined(PT_LAST_SCENE_BUILD)
#undef RTXDI_ComputeHybridShift
#undef RTXDI_FinalizePTResampling
#endif
#include "Rtxdi/Utils/RandomSamplerPerPassSeeds.hlsli"

[numthreads(RTXDI_BOILING_FILTER_GROUP_SIZE, RTXDI_BOILING_FILTER_GROUP_SIZE, 1)]
void main(uint2 pixel : SV_DispatchThreadID, uint2 local_index : SV_GroupThreadID) {
  RTXDI_PTTemporalResamplingRuntimeParameters parameters = RTXDI_EmptyPTTemporalResamplingRuntimeParameters();
  parameters.pixelPosition = pixel;
  parameters.reservoirPosition = pixel;
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  if (RAB_IsSurfaceValid(surface)) parameters.motionVector = PtMotion(pixel, surface.position, surface.view_depth);
#if defined(PT_LAST_NUMBERS)
  pt_today = surface;
  pt_today_moved = RAB_IsSurfaceValid(surface) && SurfaceMoved(pixel, surface);
#endif
  PT_SET_EYES(parameters)
  RAB_PathTracerUserData user_data = (RAB_PathTracerUserData)0;
  bool kept_previous = false;
  RTXDI_PTReservoir reservoir = RTXDI_PTTemporalResampling(
      g_Const.restirPT.temporalResampling, parameters, g_Const.restirPT.hybridShift, g_Const.restirPT.reconnection, g_Const.runtime,
      g_Const.restirPT.reservoirBuffer, RTXDI_InitRandomSampler(pixel, g_Const.runtime.frameIndex, RTXDI_PT_TEMPORAL_RESAMPLING_RANDOM_SEED),
      g_Const.restirPT.bufferIndices, kept_previous, user_data);
#if !defined(MUTANT_DISTANCE_OF_THE_DRAW)
  if (PT_SHINE_ON && kept_previous) specular_hit_distance[pixel] = PtMovedDistance(surface, reservoir, user_data);
#endif
  if (g_Const.restirPT.boilingFilter.enableBoilingFilter) {
    RTXDI_PTBoilingFilter(local_index, g_Const.restirPT.boilingFilter.boilingFilterStrength, reservoir);
  }
#if !defined(MUTANT_DUP_INPUTS_ALWAYS)
  if (RTXDI_PTNeedsDuplicationInputs(g_Const.restirPT.bufferIndices.temporalResamplingOutputBufferIndex, g_Const.restirPT))
#endif
  {
    RTXDI_PTStoreDuplicationInputs(pixel, reservoir);
  }
  RTXDI_StorePTReservoir(reservoir, g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.temporalResamplingOutputBufferIndex);
}
