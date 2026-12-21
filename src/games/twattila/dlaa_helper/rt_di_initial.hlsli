/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Path-Traced Torch Light's initial sampling (PT DI step 4c; rt_di_initial.hlsl runs it a pixel a thread, unified
// PT's primary pass can call the same): RTXDI's streamed RIS over the pixel's tile's listed lights, DI_CANDIDATES
// stratified uniform picks (source pdf 1 / listed), the target the game's light (rt_rtxdi_bridge.hlsli
// RAB_GetLightSampleTargetPdfForSurface), then the pick's visibility ray (an invisible pick discarded, its M kept:
// RTXDI's enableInitialVisibility). After rt_rtxdi_bridge.hlsli (PATH_DI).
// [OURS, by the game: the picks come from the tile's list, uniformly, not from every light or a ReGIR cell: the game's
// light shaders read one bit for each listed light, an unlisted one keeps the game's light; local lights alone, no BRDF
// ray (the game's lights are points, no ray can hit one), the sun and the sky in their own passes (ATN 12-20, Q10, Q11).]
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_INITIAL_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_INITIAL_HLSLI_

static const uint DI_CANDIDATES = 8u;  // src: spec:rtxdi-lib@b67f61c:Source/ReSTIRDI.cpp:49 numLocalLightSamples 8

// The reservoir of a DI pixel's surface (its rays from its stored origin: rt_di_initial) at `pixel`, and its pick's
// sample.
// src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/DI/Reservoir.hlsli:156 RTXDI_StreamSample over the tile's listed lights
// (source pdf 1 / listed), then the pick's visibility (RTXDI's enableInitialVisibility).
RTXDI_DIReservoir DiInitialSample(uint2 pixel, RAB_Surface surface, inout RTXDI_RandomSamplerState rng, out RAB_LightSample picked) {
  picked = RAB_EmptyLightSample();
  RTXDI_DIReservoir reservoir = RTXDI_EmptyDIReservoir();
  const uint listed = countbits(surface.members.x) + countbits(surface.members.y) + countbits(surface.members.z) + countbits(surface.members.w);
  if (listed == 0u) return reservoir;
  // DI_CANDIDATES picks however few lights the tile lists [NV: RTXDI-Library DI\InitialSampling.hlsli:272], pick i from the
  // i-th of DI_CANDIDATES equal parts of the list [NV: DI\InitialSampling.hlsli:27, :280].
  [loop]
  for (uint candidate = 0u; candidate < DI_CANDIDATES; ++candidate) {
    const float stratified = (RTXDI_GetNextRandom(rng) + (float)candidate) / (float)DI_CANDIDATES;
    const uint slot = min((uint)(stratified * (float)listed), listed - 1u);
    // The tile's list's light at `slot` (rt_lights' TileList: light_mask's tile words; without tiles the lights'
    // order).
    uint listed_light = slot;
    if (light_tile_row != 0u) listed_light = (light_mask[TileWord(pixel >> 3u, slot >> 2u)] >> ((slot & 3u) * 8u)) & 0xFFu;
    const RAB_LightInfo light = RAB_LoadLightInfo(listed_light, false);
    const float2 uv = float2(RTXDI_GetNextRandom(rng), RTXDI_GetNextRandom(rng));
    const RAB_LightSample light_sample = RAB_SamplePolymorphicLight(light, surface, uv);
    if (RTXDI_StreamSample(reservoir, light.index, uv, RTXDI_GetNextRandom(rng), RAB_GetLightSampleTargetPdfForSurface(light_sample, surface),
                           (float)listed)) {
      picked = light_sample;
    }
  }
  RTXDI_FinalizeResampling(reservoir, 1.f, reservoir.M);
  reservoir.M = 1.f;
  if (RTXDI_IsValidDIReservoir(reservoir) && !RAB_GetConservativeVisibility(surface, picked)) {
    RTXDI_StoreVisibilityInDIReservoir(reservoir, 0.f, true);
  }
  return reservoir;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_INITIAL_HLSLI_
