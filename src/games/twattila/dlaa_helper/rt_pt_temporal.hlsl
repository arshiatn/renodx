/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The unified mode's ReSTIR PT module, the temporal pass: each pixel's new path and the one its surface kept last frame, as
// one reservoir (R-1865 step P-0, b_u3d_1215 section 13). RTXDI-Library 3.2's temporal resampling (NVIDIA RTX SDKs License;
// build\downloads) over our bridge, written from RTXDI FullSample's pass. This software contains source code provided by
// NVIDIA Corporation.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/TemporalResampling.hlsl:45-108.
// Not there: the checkerboard. As in NVIDIA's pass every thread of a group
// goes through to the store: the boiling filter's barriers wait for all, and a pixel without a surface (or past the picture's
// edge, in the reservoirs' last block) gets an empty reservoir.
// PT_RAYGEN (build.ps1: the helper's builds) is NVIDIA's other form of the pass, a ray generation shader (:51-61; Shaders.cfg:64 -T lib, USE_RAY_QUERY=0),
// with our rays, ray queries, in it. It has no group: driver 595.79 gets paths wrong that are walked by pixels of one group (rt_pt_spatial.hlsl). The
// boiling filter is rt_pt_group_tests.hlsl's then.
#if defined(PT_BODY_POINTS)
#define PT_LAST_NUMBERS  // last frame's reservoirs hold last frame's numbers of the bodies (rt_pt_reservoir.hlsli)
#if PT_BODY_POINTS == 3
#define PT_LAST_SCENE_BUILD  // rt_scene.hlsli: this pass's rays may ask last frame's scene
#endif
#endif
#include "./rt_rtxdi_pt_bridge.hlsli"
#include "./rt_pt_fade_number.hlsli"
#if !defined(PT_RAYGEN)
#include "./rt_pt_boiling.hlsli"
#endif
#include "Rtxdi/PT/BoilingFilter.hlsli"
#include "Rtxdi/PT/Decorrelation.hlsli"
#include "Rtxdi/PT/DuplicationMap.hlsli"
#include "Rtxdi/PT/HybridShift.hlsli"  // first: its light sample's question keeps its name
#include "./rt_pt_point_material.hlsli"
#if defined(PT_LAST_SCENE_BUILD)
#include "./rt_pt_last_scene.hlsli"
#undef RTXDI_ComputeHybridShift  // rt_pt_fade_number.hlsli's: PtTemporalShift's own calls have it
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

#if defined(PT_RAYGEN)
[shader("raygeneration")]
void RayGen() {
  const uint2 pixel = DispatchRaysIndex().xy;
#else
#if defined(CONTROL_LONE_PIXELS)
[numthreads(1, 1, 1)]  // tests only: no pixel shares its bundle with another; without the boiling filter, which sums over the group
#else
[numthreads(RTXDI_BOILING_FILTER_GROUP_SIZE, RTXDI_BOILING_FILTER_GROUP_SIZE, 1)]
#endif
void main(uint2 pixel : SV_DispatchThreadID, uint2 local_index : SV_GroupThreadID) {
#endif
  fade_pixel = pixel;
  RTXDI_PTTemporalResamplingRuntimeParameters parameters = RTXDI_EmptyPTTemporalResamplingRuntimeParameters();
  parameters.pixelPosition = pixel;
  parameters.reservoirPosition = pixel;
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  const bool psr_stands = PtPsrStands(pixel);
  if (RAB_IsSurfaceValid(surface)) parameters.motionVector = PtShownMotion(pixel, surface);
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
  // A path joined at its first hit was not walked and never is a mirror's (spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/HybridShift.hlsli:54-57).
  // A path without a record leaves a standing one alone, and its distance.
  // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/TemporalResampling.hlsl:78-81.
  if (PT_PSR_ON && kept_previous && reservoir.rcVertexLength > 2u && user_data.psr.recorded) {
#if defined(MUTANT_PSR_NO_PLACE)
    PtStorePsr(pixel, RAB_EmptySurface(), user_data.psr, false);  // tests only: FullSample's zeros (:71-72), with a motion made of them
#else
    PtStorePsr(pixel, surface, user_data.psr, psr_stands);
#endif
#if defined(MUTANT_DISTANCE_MOVED)  // tests only: the shown path's, 0 where it was not walked again
  } else if (PT_SHINE_ON && kept_previous && !psr_stands) {
    specular_hit_distance[pixel] = user_data.first_distance;
#endif
  }
#if !defined(PT_RAYGEN)
  if (g_Const.restirPT.boilingFilter.enableBoilingFilter) {
    RTXDI_PTBoilingFilter(local_index, g_Const.restirPT.boilingFilter.boilingFilterStrength, reservoir);
  }
#endif
#if !defined(MUTANT_DUP_INPUTS_ALWAYS)
  if (RTXDI_PTNeedsDuplicationInputs(g_Const.restirPT.bufferIndices.temporalResamplingOutputBufferIndex, g_Const.restirPT))
#endif
  {
    RTXDI_PTStoreDuplicationInputs(pixel, reservoir);
  }
  RTXDI_StorePTReservoir(reservoir, g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.temporalResamplingOutputBufferIndex);
}
