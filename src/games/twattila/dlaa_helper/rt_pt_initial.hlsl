/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The unified mode's ReSTIR PT module, pass 1: each render pixel's new path, as a reservoir (R-1865 step P-0, b_u3d_1215
// section 13). RTXDI-Library 3.2's initial sampling (NVIDIA RTX SDKs License; build\downloads) over our bridge, written from
// RTXDI FullSample's pass. This software contains source code provided by NVIDIA Corporation.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/GenerateInitialSamples.hlsl:26-83.
// Not there: the checkerboard (a reservoir a pixel), its primary surface replacement ([OURS] 28) and its neighbour choice's
// own G-buffer (RAB_GetNeighborSelectionSurface reads ours). Ours: own_sky, Path-Traced Ambient's sky for the next frame's
// surfaces the screen shows: the first rays' mean, 0 with no weight where there is no surface (rt_path.hlsli PathTraceTexel's).
// With PT_LOBES the reflections' texture starts here at no light, its share 1, or 2 with the Fresnel in it (the composite's marks), and
// the hit distance at the path's own first segment: the reflections' pass leaves these pixels alone then.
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
  RTXDI_PTInitialSamplingParameters sampling = g_Const.restirPT.initialSampling;
  sampling.numInitialSamples = PT_INITIAL_SAMPLES;
  const RTXDI_PTReservoir reservoir =
      GenerateInitialSamples(sampling, parameters, g_Const.restirPT.reconnection, random, surface, user_data);
  RTXDI_StorePTReservoir(reservoir, g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.initialPathTracerOutputBufferIndex);
  if (RTXDI_PTNeedsPreservedInitialSample(g_Const.restirPT.decorrelation)) {
    RTXDI_StorePTReservoir(reservoir, g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.initialPathTracerPreservedBufferIndex);
  }
  if (PT_SHINE_ON) {
    if (!PT_DIRECT_SKY) reflection[pixel] = float4(0.f, 0.f, 0.f, ((g_Const.flags & PT_SHINE_WHOLE) != 0u) ? 2.f : 1.f);
    // A frame without reuse shows this very path: a matte lobe's draw has no reflection to tell of, 0.
    // src: dxvk-remix composite.comp.slang:1003-1009.
    const RTXDI_PTBufferIndices slots = g_Const.restirPT.bufferIndices;
    const bool reused = slots.temporalResamplingInputBufferIndex != slots.temporalResamplingOutputBufferIndex
                        || slots.spatialResamplingInputBufferIndex != slots.spatialResamplingOutputBufferIndex;
    specular_hit_distance[pixel] = (!reused && user_data.first_matte) ? 0.f : user_data.first_distance;
  }
#if defined(MUTANT_NO_OWN_SKY)
  if (sky_kept) own_sky[sky_set][pixel] = 0.f;
#else
  if (sky_kept) own_sky[sky_set][pixel] = float4(user_data.sky_sum / PT_INITIAL_SAMPLES, 1.f);
#endif
}
