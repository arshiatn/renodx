/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The ReSTIR PT module (the unified mode's, or the hybrid's Light Bounce alone, R-2801), pass 1: each render pixel's new path, as a reservoir (R-1865 step P-0, b_u3d_1215
// section 13). RTXDI-Library 3.2's initial sampling (NVIDIA RTX SDKs License; build\downloads) over our bridge, written from
// RTXDI FullSample's pass. This software contains source code provided by NVIDIA Corporation.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/GenerateInitialSamples.hlsl:26-83.
// Not there: the checkerboard (a reservoir a pixel); its neighbour choice's own G-buffer holds only what the mirrors show
// (RAB_GetNeighborSelectionSurface reads ours for the rest). Ours: own_sky, Path-Traced Ambient's sky for the next frame's
// surfaces the screen shows: the first rays' mean, 0 with no weight where there is no surface (rt_path.hlsli PathTraceTexel's).
// PT_NRD (build.ps1): its twin for NRD, which also leaves the distance the light came from (nrd_hit_distance; rt_nrd_front.hlsl reads
// no texel without a surface). Where no first ray met anything: NVIDIA's 0, "no distance", which REBLUR fills from the neighbours
// (PSRUtils.hlsli:296, UserInterface.cpp:464), while the game's ambient brings the sky (her split, :359-360); the farthest where the
// first ray brings it (PT_SKY_FIRST), as NRD-Sample's misses. There a first ray that grass stopped tells that grass's distance.
// With PT_LOBES the reflections' texture starts here at no light, its share 1, or 2 with the Fresnel in it (the composite's marks), and
// the hit distance at the path's own first segment: the reflections' pass leaves these pixels alone then.
#define PT_INITIAL_PASS  // the bridge's code for the new paths alone
#include "./rt_rtxdi_pt_bridge.hlsli"
#include "Rtxdi/PT/InitialSampling.hlsli"
#include "Rtxdi/PT/Decorrelation.hlsli"

#if defined(PATH_REORDER)
// The _ser builds (build.ps1 DxcSorted): the new paths sorted at every surface they meet, as NVIDIA's own ReSTIR PT does by default [NV: Falcor
// 759aad0 PathTracer.h:181, TracePassMinimalPayload.rt.slang:211-256; its reuse passes do not]. What this pass writes before its paths it does not
// read or write behind them (hlsl-specs 0027, "Memory coherence and visibility").
[shader("raygeneration")]
void SortedRayGen() {
  const uint2 pixel = DispatchRaysIndex().xy;
#else
[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
#endif
  fade_pixel = pixel;
  if (any(pixel >= uint2(bounce_width, bounce_height))) return;
  const bool sky_kept = PT_SKY_READ && (path_flags & (PATH_AMBIENT | PATH_SUN_LIGHT)) == (PATH_AMBIENT | PATH_SUN_LIGHT);
  const uint sky_set = ((path_flags & PATH_SKY_PARITY) != 0u) ? 1u : 0u;
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  if (!RAB_IsSurfaceValid(surface)) {
    if (sky_kept) own_sky[sky_set][pixel] = 0.f;
    if ((path_flags & PATH_REFLECT_FOG) != 0u) bounce[pixel] = 0.f;
    if (PT_SHINE_ON) {
      if (!PT_DIRECT_SKY) reflection[pixel] = 0.f;
      specular_hit_distance[pixel] = SKY_HIT_DISTANCE;
    }
    return;
  }
  const RTXDI_PathTracerRandomContext random = RTXDI_InitializePathTracerRandomContext(
      pixel, g_Const.runtime.frameIndex, RTXDI_PT_GENERATE_INITIAL_SAMPLES_RANDOM_SEED, RTXDI_PT_GENERATE_INITIAL_SAMPLES_REPLAY_RANDOM_SEED);
  RTXDI_PTInitialSamplingRuntimeParameters parameters = RTXDI_EmptyPTInitialSamplingRuntimeParameters();
  PT_SET_EYES(parameters)
  RAB_PathTracerUserData user_data = (RAB_PathTracerUserData)0;
#if defined(PT_NRD)
  user_data.nrd_distance = PT_NRD_FAR;
#endif
  RTXDI_PTInitialSamplingParameters sampling = g_Const.restirPT.initialSampling;
  sampling.numInitialSamples = PT_INITIAL_SAMPLES;
  const RTXDI_PTReservoir reservoir =
      GenerateInitialSamples(sampling, parameters, g_Const.restirPT.reconnection, random, surface, user_data);
  RTXDI_StorePTReservoir(reservoir, g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.initialPathTracerOutputBufferIndex);
  if (RTXDI_PTNeedsPreservedInitialSample(g_Const.restirPT.decorrelation)) {
    RTXDI_StorePTReservoir(reservoir, g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.initialPathTracerPreservedBufferIndex);
  }
  // The haze's own light waits in the two outputs for the last pass (rt_pt_final.hlsl), the matte one still with the base colour in it.
  if ((path_flags & PATH_REFLECT_FOG) != 0u) bounce[pixel] = StoredHalf(float4(user_data.haze_matte / PT_INITIAL_SAMPLES, 0.f));
  if (PT_SHINE_ON) {
    if (!PT_DIRECT_SKY) reflection[pixel] = float4(0.f, 0.f, 0.f, ((g_Const.flags & PT_SHINE_WHOLE) != 0u) ? 2.f : 1.f);
#if !defined(PT_MATTE)
    if ((path_flags & PATH_REFLECT_FOG) != 0u) reflection[pixel] = StoredHalf(float4(reflection[pixel].rgb + user_data.haze_shine / PT_INITIAL_SAMPLES, reflection[pixel].a));
#endif
    // A frame without reuse shows this very path: a matte lobe's draw has no reflection to tell of, 0.
    // src: dxvk-remix composite.comp.slang:1003-1009.
    const RTXDI_PTBufferIndices slots = g_Const.restirPT.bufferIndices;
    const bool reused = slots.temporalResamplingInputBufferIndex != slots.temporalResamplingOutputBufferIndex
                        || slots.spatialResamplingInputBufferIndex != slots.spatialResamplingOutputBufferIndex;
    if (PT_PSR_ON && user_data.psr.recorded) {
      PtStorePsr(pixel, surface, user_data.psr, false);
    } else {
      specular_hit_distance[pixel] = (!reused && user_data.first_matte) ? 0.f : user_data.first_distance;
    }
  }
  SER_MARK(user_data.sky_sum)
#if defined(MUTANT_NO_OWN_SKY)
  if (sky_kept) own_sky[sky_set][pixel] = 0.f;
#else
  if (sky_kept) own_sky[sky_set][pixel] = float4(user_data.sky_sum / PT_INITIAL_SAMPLES, 1.f);
#endif
#if defined(PT_NRD)
#if defined(MUTANT_MISS_FAR)  // tests only: the farthest without the first ray's sky too
  nrd_hit_distance[pixel] = user_data.nrd_distance;
#else
  nrd_hit_distance[pixel] = (PT_FIRST_SKY || user_data.nrd_distance != PT_NRD_FAR) ? user_data.nrd_distance : 0.f;
#endif
#endif
}
