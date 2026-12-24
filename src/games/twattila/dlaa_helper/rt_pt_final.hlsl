/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The ReSTIR PT module (the unified mode's, or the hybrid's Light Bounce alone, R-2801), its last pass: the light a pixel shows (R-1865 step P-0, b_u3d_1215 section 13): the
// sample the reuse kept, or, where NVIDIA's decorrelation says so, the pixel's own preserved one. RTXDI-Library 3.2 (NVIDIA
// RTX SDKs License; build\downloads) over our bridge, written from RTXDI FullSample's pass. This software contains source
// code provided by NVIDIA Corporation.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/FinalShading.hlsl:82-160.
// The bounce holds the light without the primary's base colour, w the surface's distance (what the Light Bounce's readers
// take: rt_path.hlsli's reuse). Then this frame's G-buffer becomes the last frame's (rt_pt_common.hlsli pt_previous_*).
// PT_RESTCV (tests only, with PT_COLOUR): no neighbours' pass ran (the Fast preset), so ReSTCV's colour F over time is what a pixel shows
// and what the next frame reads (rt_pt_restcv.hlsli, whose notice holds here too).
#include "./rt_rtxdi_pt_bridge.hlsli"
#include "Rtxdi/PT/Decorrelation.hlsli"

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  if (any(pixel >= uint2(bounce_width, bounce_height))) return;
  const uint slot = g_Const.restirPT.bufferIndices.finalShadingInputBufferIndex;
#if defined(PT_RESTCV)
  // src: ReSTCV ReSTIRPTPass.cpp:821-824 (without neighbours the result over time is copied to last frame's).
  float3 restcv_colour = pt_restcv[PtRestcvPlace(pixel, 0u)];
#if !defined(MUTANT_RESTCV_EMPTIED_SPEAKS)  // tests only
  // A path the firefly test emptied (count 0; without Ray Reconstruction only) has no say here either, as without a partner in
  // rt_pt_pair_spatial.hlsl [OURS OP-343: the authors have no such test].
  if (!RTXDI_IsValidPTReservoir(RTXDI_LoadPTReservoir(g_Const.restirPT.reservoirBuffer, pixel, slot))) restcv_colour = 0.f;
#endif
#if !defined(MUTANT_RESTCV_FAST_NOT_KEPT)  // tests only
  pt_restcv[PtRestcvPlace(pixel, 1u)] = restcv_colour;
#endif
#endif
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  if (!RAB_IsSurfaceValid(surface)) {
#if !defined(MUTANT_KEEP_INVALID)
    RTXDI_StorePTReservoir(RTXDI_EmptyPTReservoir(), g_Const.restirPT.reservoirBuffer, pixel, slot);
#endif
    bounce[pixel] = 0.f;
    return;
  }
  RTXDI_PTReservoir reservoir = RTXDI_LoadPTReservoir(g_Const.restirPT.reservoirBuffer, pixel, slot);
#if defined(PT_COLOUR)
  const float swap_odds =
#endif
  RTXDI_PTApplyDecorrelation(pixel, pixel, reservoir, g_Const.restirPT.decorrelation, g_Const.restirPT.bufferIndices,
                             g_Const.restirPT.reservoirBuffer, g_Const.runtime.frameIndex);
  // [OURS] 35: a pixel without a base colour shows no light, and its w 0 keeps it out of the Light Bounce apply's gather,
  // which would spread its 0 over its neighbours (the add-on's light_bounce_apply.hlsli).
  const float3 colour = PtLobeColour(surface);
#if defined(PT_RESTCV)
  // As rt_pt_pair_spatial.hlsl shows it, below 0 too, to NRD as well (OP-344 there). src: ReSTCV TemporalReuse.cs.slang:387-401.
  bounce[pixel] = any(colour > 0.f) ? float4(PtRestcvFinite(restcv_colour / colour), positions[pixel].w) : 0.f;
#endif
#if defined(PT_COLOUR)
  // The pick left the light of all the paths it weighed here (R-2562), or the lines above ReSTCV's. Only where NVIDIA's decorrelation took the pixel's own new
  // path is that one shown instead: its dice, thrown again (spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/Decorrelation.hlsli:116-120).
  RTXDI_RandomSamplerState dice = RTXDI_InitRandomSampler(pixel, g_Const.runtime.frameIndex, RTXDI_PT_FINAL_SHADING_RANDOM_SEED);
  if (RTXDI_GetNextRandom(dice) < swap_odds)
#endif
  bounce[pixel] = any(colour > 0.f) ? float4(PtDemodulate(reservoir.weightSum * reservoir.targetFunction, colour), positions[pixel].w) : 0.f;
#if defined(MUTANT_SKY_TWICE)
  bounce[pixel] += float4(own_sky[((path_flags & PATH_SKY_PARITY) != 0u) ? 1u : 0u][pixel].rgb, 0.f);  // tests only
#endif

  const uint2 material = PtPackMaterial(RAB_GetMaterial(surface));
  pt_previous_normals[pixel] = OctahedralEncode(surface.normal);
  pt_previous_base_colour[pixel] = material.x | (Planar(int2(pixel), positions[pixel], surface.normal) ? PT_PLANAR : 0u);
  pt_previous_specular_rough[pixel] = material.y;
}
