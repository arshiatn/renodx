/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The ReSTIR PT module (the unified mode's, or the hybrid's Light Bounce alone, R-2801), pass 1: each render pixel's new path, as a reservoir (R-1865 step P-0, b_u3d_1215
// section 13). RTXDI-Library 3.2's initial sampling (NVIDIA RTX SDKs License; build\downloads) over our bridge, written from
// RTXDI FullSample's pass. This software contains source code provided by NVIDIA Corporation.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/GenerateInitialSamples.hlsl:26-83.
// Not there: the checkerboard (a reservoir a pixel), its primary surface replacement ([OURS] 28) and its neighbour choice's
// own G-buffer (RAB_GetNeighborSelectionSurface reads ours). Ours: own_sky, Path-Traced Ambient's sky for the next frame's
// surfaces the screen shows: the first rays' mean, 0 with no weight where there is no surface (rt_path.hlsli PathTraceTexel's).
// PT_RESTCV (tests only): the new path's whole light, for rt_pt_restcv.hlsli's colour; with PT_NRD its twin for NRD.
// PT_NRD (build.ps1): its twin for NRD, which also leaves the distance the light came from (nrd_hit_distance; rt_nrd_front.hlsl reads
// no texel without a surface). Where no first ray met anything: NVIDIA's 0, "no distance", which REBLUR fills from the neighbours
// (PSRUtils.hlsli:296, UserInterface.cpp:464), while the game's ambient brings the sky (her split, :359-360); the farthest where the
// first ray brings it (PT_SKY_FIRST), as NRD-Sample's misses.
#include "./rt_rtxdi_pt_bridge.hlsli"
#include "Rtxdi/PT/InitialSampling.hlsli"
#include "Rtxdi/PT/Decorrelation.hlsli"

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  if (any(pixel >= uint2(bounce_width, bounce_height))) return;
  const bool sky_kept = (path_flags & (PATH_AMBIENT | PATH_SUN_LIGHT)) == (PATH_AMBIENT | PATH_SUN_LIGHT);
  const uint sky_set = ((path_flags & PATH_SKY_PARITY) != 0u) ? 1u : 0u;
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  if (!RAB_IsSurfaceValid(surface)) {
    if (sky_kept) own_sky[sky_set][pixel] = 0.f;
#if defined(PT_RESTCV)
    pt_restcv[PtRestcvPlace(pixel, 0u)] = 0.f;
#endif
    return;
  }
  const RTXDI_PathTracerRandomContext random = RTXDI_InitializePathTracerRandomContext(
      pixel, g_Const.runtime.frameIndex, RTXDI_PT_GENERATE_INITIAL_SAMPLES_RANDOM_SEED, RTXDI_PT_GENERATE_INITIAL_SAMPLES_REPLAY_RANDOM_SEED);
  RTXDI_PTInitialSamplingRuntimeParameters parameters = RTXDI_EmptyPTInitialSamplingRuntimeParameters();
  PT_SET_EYES(parameters)
  RAB_PathTracerUserData user_data = (RAB_PathTracerUserData)0;
#if defined(PT_NRD)
  user_data.first_distance = PT_NRD_FAR;
#endif
  const RTXDI_PTReservoir reservoir =
      GenerateInitialSamples(g_Const.restirPT.initialSampling, parameters, g_Const.restirPT.reconnection, random, surface, user_data);
  RTXDI_StorePTReservoir(reservoir, g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.initialPathTracerOutputBufferIndex);
  if (RTXDI_PTNeedsPreservedInitialSample(g_Const.restirPT.decorrelation)) {
    RTXDI_StorePTReservoir(reservoir, g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.initialPathTracerPreservedBufferIndex);
  }
#if defined(PT_RESTCV)
  pt_restcv[PtRestcvPlace(pixel, 0u)] = pt_whole_light / g_Const.restirPT.initialSampling.numInitialSamples;
#endif
#if defined(MUTANT_NO_OWN_SKY)
  if (sky_kept) own_sky[sky_set][pixel] = 0.f;
#else
  if (sky_kept) own_sky[sky_set][pixel] = float4(user_data.sky_sum / g_Const.restirPT.initialSampling.numInitialSamples, 1.f);
#endif
#if defined(PT_NRD)
#if defined(MUTANT_MISS_FAR)  // tests only: the farthest without the first ray's sky too
  nrd_hit_distance[pixel] = user_data.first_distance;
#else
  nrd_hit_distance[pixel] = (PT_FIRST_SKY || user_data.first_distance != PT_NRD_FAR) ? user_data.first_distance : 0.f;
#endif
#endif
}
