/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Path-Traced Torch Light's initial sampling (PT DI step 4c; rt_di_initial.hlsl runs it a pixel a thread): RTXDI's streamed RIS over the pixel's tile's listed lights, the block's torch tries
// stratified uniform picks (source pdf 1 / listed), the target the game's light (rt_rtxdi_bridge.hlsli
// RAB_GetLightSampleTargetPdfForSurface), then the pick's visibility ray (an invisible pick discarded, its M kept:
// RTXDI's enableInitialVisibility). After rt_rtxdi_bridge.hlsli (PATH_DI).
// With LIGHTS_ALL (Torch and Fire Lights "All") the picks are NVIDIA's: the block's tries of the surface's ReGIR cell over the
// whole list, a power tile's outside the onion [NV: RTXDI FullSample DI\GenerateInitialSamples.hlsl:38-55, ReGIR_RIS].
// [OURS, by the game, the steps up to 128: the picks come from the tile's list, uniformly, not from every light or a ReGIR
// cell: the game's light shaders read one bit for each listed light, an unlisted one keeps the game's light. In every step local
// lights alone, no BRDF ray (the game's lights are points, no ray can hit one), the sky in its own passes (ATN 12-20, Q10) but with DI_SKY.]
// With DI_SUN the sun is the second kind of light: RTXDI's one try of its infinite lights, joined with the torches' pick as
// RTXDI joins its kinds [NV: DI\InitialSampling.hlsli:605-668 RTXDI_SampleLightsForSurface, UserInterface.cpp:252, :278].
// With DI_SKY the sky is the third: RTXDI's one try of its map's tiles [NV: DI\InitialSampling.hlsli:458-493 RTXDI_SampleEnvironmentMap] and one
// ray by the surface's own lobe [NV: :501-589 RTXDI_SampleBrdf], each weighed by both's chances. Without a map no try of
// it [NV: RTXDI FullSample LightingPasses.cpp:492-494] and the ray alone (rt_di_presets.hpp SurfaceRayAlone).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_INITIAL_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_INITIAL_HLSLI_

// The reservoir of a DI pixel's surface (its rays from its stored origin: rt_di_initial) at `pixel`, and its pick's
// sample.
// src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/DI/Reservoir.hlsli:156 RTXDI_StreamSample over the tile's listed lights
// (source pdf 1 / listed), then the pick's visibility (RTXDI's enableInitialVisibility).
RTXDI_DIReservoir DiInitialSample(uint2 pixel, RAB_Surface surface, inout RTXDI_RandomSamplerState rng, out RAB_LightSample picked) {
  picked = RAB_EmptyLightSample();
  RTXDI_DIReservoir reservoir = RTXDI_EmptyDIReservoir();
  const RTXDI_DIInitialSamplingParameters parameters = di_settings.initialSamplingParams;
  // One balance between the kinds' own tries and the surface ray's for them all [NV: DI\InitialSampling.hlsli:612].
  const RTXDI_InitialSamplingMisData mis_data = RTXDI_ComputeInitialSamplingMisData(parameters);
  // The cell's jitter shared by a block of pixels [NV: DI\GenerateInitialSamples.hlsl:39, tileRng].
  RTXDI_RandomSamplerState tile_rng = RabSampler(uint4(pixel / RTXDI_TILE_SIZE_IN_PIXELS, frame, DIM_DI_INITIAL + 2u));
  if ((lights_in_bounce & LIGHTS_ALL) != 0u) {
    RAB_LightSample last_candidate;
    reservoir = RTXDI_SampleLocalLights(rng, tile_rng, surface, parameters, mis_data, parameters.localLightSamplingMode, RegirLights(), RegirLightTiles(), regir, last_candidate);
    // The pick's sample from its reservoir, as rt_di_shade makes it: dxc 1.9.2609.5 leaves the library's out sample, which it sets
    // nowhere before its loop, the last candidate's, so the ray below asked for another torch (a fifth too dark, tw_rt_di 26).
    if (RTXDI_IsValidDIReservoir(reservoir)) {
      picked = RAB_SamplePolymorphicLight(RAB_LoadLightInfo(RTXDI_GetDIReservoirLightIndex(reservoir), false), surface, RTXDI_GetDIReservoirSampleUV(reservoir));
    }
  } else if (any(surface.members != 0u)) {
    const uint listed = countbits(surface.members.x) + countbits(surface.members.y) + countbits(surface.members.z) + countbits(surface.members.w);
    // As many picks however few lights the tile lists [NV: RTXDI-Library DI\InitialSampling.hlsli:272], pick i from the
    // i-th of as many equal parts of the list [NV: DI\InitialSampling.hlsli:27, :280].
    const uint tries = parameters.numLocalLightSamples;
    [loop]
    for (uint candidate = 0u; candidate < tries; ++candidate) {
      const float stratified = (RTXDI_GetNextRandom(rng) + (float)candidate) / (float)tries;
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
  }
  if ((di_flags & DI_SUN) != 0u) {
    RTXDI_LightBufferRegion region = (RTXDI_LightBufferRegion)0;
    region.firstLightIndex = SUN_LIGHT;
    region.numLights = 1u;
    RAB_LightSample candidate;  // not read, as the cells' last one above
    const RTXDI_DIReservoir sun_pick = RTXDI_SampleInfiniteLights(rng, surface, parameters.numInfiniteLightSamples, region, candidate);
    RTXDI_DIReservoir joined = RTXDI_EmptyDIReservoir();
    RTXDI_CombineDIReservoirs(joined, reservoir, 0.5f, reservoir.targetPdf);
    RTXDI_CombineDIReservoirs(joined, sun_pick, RTXDI_GetNextRandom(rng), sun_pick.targetPdf);
    if ((di_flags & DI_SKY) != 0u) {
      RTXDI_LightBufferParameters sky_alone = (RTXDI_LightBufferParameters)0;
      sky_alone.environmentLightParams.lightPresent = 1u;
      sky_alone.environmentLightParams.lightIndex = SKY_LIGHT;
      const RTXDI_DIReservoir map_pick = RTXDI_SampleEnvironmentMap(rng, tile_rng, surface, parameters, mis_data, sky_alone.environmentLightParams,
                                                                    SkyTiles(), candidate);
      RAB_Surface toward_sky = surface;
      toward_sky.origin = surface.sky_origin;  // RTXDI's ray leaves from RAB_GetSurfaceWorldPos
      const RTXDI_DIReservoir sky_pick = RTXDI_SampleBrdf(rng, toward_sky, parameters.numBrdfSamples, parameters.brdfCutoff, parameters.brdfRayMinT, mis_data,
                                                          tile_rng, sky_alone, candidate);
      RTXDI_CombineDIReservoirs(joined, map_pick, RTXDI_GetNextRandom(rng), map_pick.targetPdf);
      RTXDI_CombineDIReservoirs(joined, sky_pick, RTXDI_GetNextRandom(rng), sky_pick.targetPdf);
    }
    RTXDI_FinalizeResampling(joined, 1.f, 1.f);
    joined.M = 1.f;
    reservoir = joined;
    if (RTXDI_IsValidDIReservoir(joined)) {
      const RAB_LightInfo kept = RAB_LoadLightInfo(RTXDI_GetDIReservoirLightIndex(joined), false);
      picked = RAB_SamplePolymorphicLight(kept, surface, RTXDI_GetDIReservoirSampleUV(joined));
    }
  }
  if (parameters.enableInitialVisibility != 0u && RTXDI_IsValidDIReservoir(reservoir) && !RAB_GetConservativeVisibility(surface, picked)) {
    RTXDI_StoreVisibilityInDIReservoir(reservoir, 0.f, true);
  }
  return reservoir;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_INITIAL_HLSLI_
