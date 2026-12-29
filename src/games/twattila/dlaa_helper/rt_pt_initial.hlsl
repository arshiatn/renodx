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
// first ray brings it (PT_SKY_FIRST), or a shiny surface's shine of it, as NRD-Sample's misses. There a first ray that grass stopped tells that grass's distance. A first direction
// under the drawn triangle has no ray: 0 in both.
// With PT_LOBES the reflections' texture starts here at no light, its share 1, or 2 with the Fresnel in it (the composite's marks), and
// the hit distance at the path's own first segment: the reflections' pass leaves these pixels alone then.
// The smoke on the new path's first way adds its own light beside the reservoir, as the haze does; what it takes from the light the pixel
// shows, rt_pt_final.hlsl asks on that light's own way.
// PT_RAYGEN (build.ps1: the helper's builds) is NVIDIA's other form of the pass, a ray generation shader (:27-36; Shaders.cfg:62 -T lib, USE_RAY_QUERY=0),
// with our rays, ray queries, in it. It has no group: driver 595.79 gets paths wrong that are walked by pixels of one group (rt_pt_spatial.hlsl).
#define PT_INITIAL_PASS  // the bridge's code for the new paths alone
#if defined(RT_HIT_MATERIALS) && !defined(PT_MATTE)
#define PT_PICTURE_KEPT  // its first paths leave what the pixel's mirrors show (pt_psr_picture)
#endif
// The smoke with its own light (rt_smoke_rays.hlsli SmokeAlong): this light is not kept.
#define SMOKE_READ
#define SMOKE_LIT
#define SMOKE_FLAMES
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
#elif defined(PT_RAYGEN)
[shader("raygeneration")]
void RayGen() {
  const uint2 pixel = DispatchRaysIndex().xy;
#else
#if defined(CONTROL_LONE_PIXELS)
[numthreads(1, 1, 1)]  // tests only: no pixel shares its bundle with another
#else
[numthreads(8, 8, 1)]
#endif
void main(uint2 pixel : SV_DispatchThreadID) {
#endif
  fade_pixel = pixel;
  if (any(pixel >= uint2(bounce_width, bounce_height))) return;
  const bool sky_kept = PT_SKY_READ && (path_flags & (PATH_AMBIENT | PATH_SUN_LIGHT)) == (PATH_AMBIENT | PATH_SUN_LIGHT);
  const uint sky_set = ((path_flags & PATH_SKY_PARITY) != 0u) ? 1u : 0u;
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  if (!RAB_IsSurfaceValid(surface)) {
    if (sky_kept) own_sky[sky_set][pixel] = 0.f;
    if (PtWayLight()) bounce[pixel] = 0.f;
    if (PT_SHINE_ON) {
      if (!PT_DIRECT_SKY) reflection[pixel] = 0.f;
      specular_hit_distance[pixel] = SKY_HIT_DISTANCE;
    }
    return;
  }
#if defined(PT_PICTURE_KEPT) && !defined(PATH_REORDER)
  if (PT_PSR_ON) pt_psr_picture[pixel] = 0.f;
#endif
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
#if defined(PT_PICTURE_KEPT) && defined(PATH_REORDER)
  if (PT_PSR_ON) pt_psr_picture[pixel] = pt_kept_picture;
#endif
  RTXDI_StorePTReservoir(reservoir, g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.initialPathTracerOutputBufferIndex);
  if (RTXDI_PTNeedsPreservedInitialSample(g_Const.restirPT.decorrelation)) {
    RTXDI_StorePTReservoir(reservoir, g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.initialPathTracerPreservedBufferIndex);
  }
  // The haze's own light, 0 without haze, waits in the two outputs for the last pass (rt_pt_final.hlsl), the matte one still with the base colour in it.
  if (PtWayLight()) bounce[pixel] = StoredHalf(float4(user_data.haze_matte / PT_INITIAL_SAMPLES, 0.f));
  if (PT_SHINE_ON) {
    if (!PT_DIRECT_SKY) reflection[pixel] = float4(0.f, 0.f, 0.f, ((g_Const.flags & PT_SHINE_WHOLE) != 0u) ? 2.f : 1.f);
#if !defined(PT_MATTE)
    if (PtWayLight()) reflection[pixel] = StoredHalf(float4(reflection[pixel].rgb + user_data.haze_shine / PT_INITIAL_SAMPLES, reflection[pixel].a));
#endif
    // Ray Reconstruction's hit distance is this frame's own first ray's, whatever path the reuse shows; a matte lobe's draw has no reflection
    // to tell of, 0. src: dxvk-remix integrate_nee.comp.slang:118-131, restir_gi_final_shading.comp.slang:406.
    if (PT_PSR_ON && user_data.psr.recorded) {
#if defined(PT_PSR_LIGHT)
      // The light that was kept is no picked one: the path's own way on [NV: PSRUtils.hlsli:264-274].
      if (!RTXDI_ConnectsToNeeLight(reservoir)) {
        user_data.psr.light_distance = user_data.psr.main_distance;
        user_data.psr.light = user_data.psr.main_light;
      }
#endif
      PtStorePsr(pixel, surface, user_data.psr, false);
    } else {
#if defined(MUTANT_DISTANCE_OF_MATTE)  // tests only: the matte lobe's ray too
      specular_hit_distance[pixel] = user_data.first_distance;
#else
      specular_hit_distance[pixel] = user_data.first_matte ? 0.f : user_data.first_distance;
#endif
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
#if defined(PT_MATTE)
#define PT_MISS_LIGHTS PT_FIRST_SKY
#else
#define PT_MISS_LIGHTS PT_FIRST_SKY || (PtShines(surface) && !PT_DIRECT_SKY)  // [NV: NRD-Sample a4f1be9 RaytracingShared.hlsli:662, a miss is INF]
#endif
#if defined(PT_PSR_LIGHT)
  if (!(PT_PSR_ON && user_data.psr.recorded))  // else PtStorePsr's: behind a mirror from the surface it shows on
#endif
  nrd_hit_distance[pixel] = (PT_MISS_LIGHTS || user_data.nrd_distance != PT_NRD_FAR) ? user_data.nrd_distance : 0.f;
#endif
#endif
  // The smoke on this pixel's own new way, over the haze: it dims the haze's light and adds its own, shown with the pixel, never kept
  // [OURS OP-442: beside the reservoir; RTX Remix keeps it inside (integrator_indirect.slangh:418, :1241), where a neighbour's and an older
  // frame's smoke would show here and each card's haze would belong to another ray's way]. Last
  // of all, so that nothing waits over the cards. With more than one new path a pixel (tests) the length is the last one's, the draw the first's.
  if ((smoke_store & SMOKE_STORE_BOXES) != 0u && user_data.first_distance > 0.f) {
    // The way's draw again, behind the library's four numbers: the place RTXDI_GetRngForShading names, but an empty reservoir holds no seed.
    RTXDI_RandomSamplerState numbers = RTXDI_CreateRandomSamplerFromDirectSeed(random.replayRandomSamplerState.seed, random.replayRandomSamplerState.index + 4u);
    RTXDI_BrdfRaySample drawn = RTXDI_EmptyBrdfRaySample();
    PtDraw(surface, numbers, drawn.outDirection, drawn.properties);
    const float range = min(user_data.first_distance, SMOKE_SKY_WAY);
    const float flames = PtFlames(surface);
    float3 matte_weight = PtLobeColour(surface);
#if !defined(PT_MATTE)
    float3 shine_weight = 0.f;
    if (PtShines(surface)) {
      PtWeigh(surface, drawn);
      const float3 weight = (drawn.outPdf > 0.f) ? drawn.brdfTimesNoL / drawn.outPdf : 0.f;
      PtHazeShares(surface, drawn.outDirection, drawn.properties.IsDelta(), matte_weight, shine_weight);
      matte_weight *= weight;
      shine_weight *= weight;
    }
    [branch] if (flames > 0.f && any(shine_weight > 0.f)) {
      float3 smoke_light = 0.f;
      const float smoke = SmokeAlong(surface.origin, drawn.outDirection, range * 1.001f, surface.origin - drawn.outDirection * distance(surface.origin, Camera()), smoke_light, flames);
      // All that lies here came down this way while PT_DIRECT_SKY is false. On the day the direct light's sky lies here too, the haze's part alone takes `smoke`.
      reflection[pixel] = StoredHalf(float4(reflection[pixel].rgb * smoke + select(isfinite(smoke_light), smoke_light, 0.f) * shine_weight, reflection[pixel].a));
      shine_weight = 0.f;
#if defined(PT_PICTURE_KEPT)
      user_data.psr.sky *= smoke;  // its own light stays out, as in the water's (rt_pt_water.hlsl)
#endif
    }
    [branch] if (any(matte_weight > 0.f) || any(shine_weight > 0.f)) {
#else
    [branch] if (any(matte_weight > 0.f)) {
#endif
      // No flames: the matte light's, and a rough surface's shine shows none either.
      float3 smoke_light = 0.f;
      const float smoke = SmokeOnWay(surface.origin, drawn.outDirection, range, smoke_light);
      smoke_light = select(isfinite(smoke_light), smoke_light, 0.f);
#if !defined(PT_MATTE)
      if (any(shine_weight > 0.f)) reflection[pixel] = StoredHalf(float4(reflection[pixel].rgb * smoke + smoke_light * shine_weight, reflection[pixel].a));
#endif
      // None on a way that met nothing where the sky is the game's own ambient: that stands undimmed there (rt_path.hlsli PathTraceTexel). The sky
      // of the torches' memory is dimmed by its own ray (rt_di_shade.hlsl StoreSky).
      if (user_data.first_distance >= SKY_HIT_DISTANCE && !PT_AMBIENT_SKY) smoke_light = 0.f;
      bounce[pixel] = StoredHalf(float4(bounce[pixel].rgb * smoke + smoke_light * matte_weight, 0.f));
    }
  }
#if defined(PT_PICTURE_KEPT)
  // Over the record of a mirror that this one shows: the sky lies behind all of them.
  if (PT_PSR_ON && any(user_data.psr.sky > 0.f)) {
    pt_psr_albedo[pixel] = PtPackSteadyLight(user_data.psr.sky);
    pt_psr_motion[pixel] = float4(0.f, PT_PSR_SOLID_SKY, 0.f, -PT_PSR_STAMP);
  }
#endif
}
