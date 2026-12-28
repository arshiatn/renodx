/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The unified mode's ReSTIR PT module, the spatial pass: each pixel's path and those of its neighbours as one reservoir
// (R-1865 step P-0, b_u3d_1215 section 13). RTXDI-Library 3.2 (NVIDIA RTX SDKs License;
// build\downloads) over our bridge, written from RTXDI FullSample's pass. This software contains source code provided by
// NVIDIA Corporation.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/SpatialResampling.hlsl:29-80.
// Not there: the checkerboard. As in the temporal pass every thread of a group
// goes through to the store: the firefly test's barriers wait for all. With PT_MATCHED (Matched ReSTIR Neighbours) the
// neighbours are rt_pt_select.hlsl's.
// PT_RAYGEN (build.ps1: the helper's builds) is NVIDIA's other form of the pass, a ray generation shader (:36-46; Shaders.cfg:66 -T lib, USE_RAY_QUERY=0;
// RTXPT's RTXDI/SpatialResampling.hlsl:18-28 has the same two), with our rays, ray queries, in it, as NVIDIA's RTX Remix has them (RayQueryRayGen,
// dxvk-remix a437ee8 rtx_pathtracer_integrate_indirect.h:36 and .cpp:717-719) and RTXPT's path tracer (PathTracerSample.hlsl:127).
// Driver 595.79 translates the compute form wrongly where
// pixels share a group: with the shine and the hits' materials the path walked again behind the neighbours (SpatialResampling.hlsli BiasCorrection)
// read a fixed place of a fixed buffer at address 0x8000000000000080, a lost card in the first frame; with one pixel to a group the same text runs whole.
// The firefly test is rt_pt_group_tests.hlsl's then.
// PT_NEIGHBOURS_BY_HISTORY: how many neighbours a pixel takes whose history was lost. 1 ships [OURS, the maintainer's word of
// 12-22]: 4 for every such pixel, whatever its own path is, as RTXDI's own direct light asks its history alone
// (DI/SpatialResampling.hlsli:93, :211). 0, the test arm, is NVIDIA's rule: 4 where the pixel's own path joins at its first
// hit, else 1 (spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/SpatialResampling.hlsli:92-105). That number hangs on the path it then
// weighs, so the paths' shares do not sum to 1 and the first frames of a freshly uncovered place are too dark (test\tw_rt_pt
// S-2: 0.88 of the light where all four count, 1.00 here). The cost of 1: up to 3 more shifts at those pixels, also of paths
// drawn again.
#include "./rt_rtxdi_pt_bridge.hlsli"
#include "./rt_pt_fade_number.hlsli"
#if !defined(PT_RAYGEN)
#include "./rt_pt_boiling.hlsli"
#endif
#include "Rtxdi/PT/Decorrelation.hlsli"
#include "Rtxdi/PT/DuplicationMap.hlsli"
#include "Rtxdi/Utils/Checkerboard.hlsli"  // before the resampling, which calls it without an include of its own
#include "Rtxdi/PT/SpatialResampling.hlsli"
#include "Rtxdi/Utils/RandomSamplerPerPassSeeds.hlsli"

#if !defined(PT_NEIGHBOURS_BY_HISTORY)
#define PT_NEIGHBOURS_BY_HISTORY 1
#endif

#if defined(PT_RAYGEN)
[shader("raygeneration")]
void RayGen() {
  const uint2 pixel = DispatchRaysIndex().xy;
  const uint2 local_index = 0u;  // asked by no one: without the filter the library's function only clears the flag
#else
#if defined(CONTROL_LONE_PIXELS)
[numthreads(1, 1, 1)]  // tests only: no pixel shares its bundle with another; without the firefly test, which sums over the group
#else
[numthreads(RTXDI_BOILING_FILTER_GROUP_SIZE, RTXDI_BOILING_FILTER_GROUP_SIZE, 1)]
#endif
void main(uint2 pixel : SV_DispatchThreadID, uint2 local_index : SV_GroupThreadID) {
#endif
  fade_pixel = pixel;
  RTXDI_PTSpatialResamplingRuntimeParameters parameters = RTXDI_EmptyPTSpatialResamplingRuntimeParameters();
  parameters.pixelPosition = pixel;
  parameters.reservoirPosition = pixel;
  parameters.viewportSize = uint2(width, height);
  PT_SET_EYES(parameters)
  RAB_PathTracerUserData user_data = (RAB_PathTracerUserData)0;
  bool took_neighbour = false;
  RTXDI_PTSpatialResamplingParameters spatial = g_Const.restirPT.spatialResampling;
#if PT_NEIGHBOURS_BY_HISTORY
  const RTXDI_PTReservoir own = RTXDI_LoadPTReservoir(g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.spatialResamplingInputBufferIndex);
  if ((spatial.duplicationBasedHistoryReduction != 0u) ? RTXDI_GetShouldBoostSpatialSamples(own) : (spatial.maxTemporalHistory > own.M)) {
    spatial.numSpatialSamples = max(spatial.numSpatialSamples, spatial.numDisocclusionBoostSamples);
  }
#endif
  RTXDI_PTReservoir reservoir = RTXDI_PTSpatialResampling(
      parameters, spatial, g_Const.restirPT.hybridShift, g_Const.restirPT.reconnection,
      g_Const.restirPT.reservoirBuffer, g_Const.restirPT.bufferIndices, g_Const.runtime,
      RTXDI_InitRandomSampler(pixel, g_Const.runtime.frameIndex, RTXDI_PT_SPATIAL_RESAMPLING_RANDOM_SEED), took_neighbour, user_data);
  // With several neighbours the last one walked counts, as in NVIDIA's pass: every mirror's draw of a pixel meets the same first surface.
  // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/SpatialResampling.hlsl:70-73; the rest is the temporal pass's.
  if (PT_SHINE_ON && took_neighbour) {
    const bool psr_stands = PtPsrStands(pixel);
    const bool psr_seen = PT_PSR_ON && reservoir.rcVertexLength > 2u && user_data.psr.recorded;
    const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
    if (psr_seen) {
      PtStorePsr(pixel, surface, user_data.psr, psr_stands);
#if !defined(MUTANT_DISTANCE_OF_THE_DRAW)
    } else if (!psr_stands) {
      specular_hit_distance[pixel] = PtMovedDistance(surface, reservoir, user_data);
#endif
    }
  }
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
