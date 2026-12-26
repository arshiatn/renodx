/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The unified mode's water: what a wave mirrors, one path of the shared paths' own kind a pixel (rt_rtxdi_pt_bridge.hlsli: sun, torches and
// bounces at every hit) from the water's surface, without reservoirs, in the reflections' request (rt_d3d12.hpp Paths). The land's shine
// is there already (rt_pt_final.hlsl); this pass leaves it alone. What lies under the water stays the game's.
// NVIDIA keeps no reservoirs for what water or glass mirrors: RTXDI FullSample draws them in a pass of their own, one mirror ray over
// their own pixels (spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/GlassPass.hlsl); RTX Remix lights what the ray meets without
// ReSTIR GI (dxvk-remix integrator_direct.slangh:497-522, integrator_indirect.slangh:1232).
// The path is RTXDI-Library 3.2's initial sampling (NVIDIA RTX SDKs License; build\downloads), as rt_pt_initial.hlsl's. This software
// contains source code provided by NVIDIA Corporation.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/GenerateInitialSamples.hlsl:26-83.
// Nothing of it is stored for another frame or pixel, and own_sky stays the surface's below.
#include "./rt_rtxdi_pt_bridge.hlsli"
#include "Rtxdi/PT/InitialSampling.hlsli"

// Past the library's own passes' (Rtxdi/Utils/RandomSamplerPerPassSeeds.hlsli: up to 26).
static const uint PT_WATER_SEED = 41u;
static const uint PT_WATER_REPLAY_SEED = 42u;

// The water's roughness in Ray Reconstruction's guides (aa_rr_guides.cs_5_0.hlsl), whose own layer rr_psr.hlsl takes out again.
static const float WATER_GUIDE_ROUGHNESS = 0.0300061f;

// The share of the mirrored light in the picture: the game's own, for its second blur multiplies this light by it (0x81D33CEF :144-158,
// at the gloss and colour every water shader writes: sqrt(cos(1.53938 * 0.88))). Not Schlick's: a layer weighs by the light it brings.
// src: spec:rtxpt@303b408:Rtxpt/ProcessingPasses/DenoisingGuidesBaker.hlsl:392-408.
float3 WaterShare(float3 f0, float n_dot_v) {
#if defined(MUTANT_WATER_SCHLICK)
  const float grazing = pow(1.f - saturate(n_dot_v), 5.f);  // tests only
#else
  const float grazing = 0.4631f * pow(max(1.f - 2.f * n_dot_v * n_dot_v, 0.f), 10.f);
#endif
  return f0 + (1.f - f0) * grazing;
}

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  fade_pixel = pixel;
  if (any(pixel >= uint2(bounce_width, bounce_height))) return;
#if !defined(MUTANT_WATER_EVERYWHERE)  // tests only: over the land's shine too
  if (specular_f0[pixel].a < 0.5f) return;
#endif
  RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  if (!RAB_IsSurfaceValid(surface)) return;
  const float3 f0 = PtLinearF0(PT_GUIDE_F0(pixel));
  // A mirror without a colour of its own: the game's shader multiplies its share in.
  surface.albedo = 0.f;
  surface.roughness = 0.f;
  surface.specular_f0 = 1.f;
  const RTXDI_PathTracerRandomContext random =
      RTXDI_InitializePathTracerRandomContext(pixel, g_Const.runtime.frameIndex, PT_WATER_SEED, PT_WATER_REPLAY_SEED);
  RTXDI_PTInitialSamplingRuntimeParameters parameters = RTXDI_EmptyPTInitialSamplingRuntimeParameters();
  PT_SET_EYES(parameters)
  RTXDI_PTInitialSamplingParameters sampling = g_Const.restirPT.initialSampling;
  sampling.numInitialSamples = 1u;
  RAB_PathTracerUserData user_data = (RAB_PathTracerUserData)0;
  const RTXDI_PTReservoir reservoir = GenerateInitialSamples(sampling, parameters, g_Const.restirPT.reconnection, random, surface, user_data);
  float3 light = reservoir.weightSum * reservoir.targetFunction;
#if !defined(MUTANT_WATER_NO_GUARD)  // tests only
  // What is no light leaves the pass as none, as the land's (rt_pt_final.hlsl).
  // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/FinalShading.hlsl:40-47 InvalidPixelGuard.
  light = select(and(isfinite(light), light >= 0.f), light, 0.f);
#endif
#if !defined(MUTANT_WATER_NO_FOG)
  // The game's fog up to what the ray met; it adds none on its sky. This line goes when the paths dim their light themselves (R-2673).
  if (user_data.first_distance > 0.f && user_data.first_distance < SKY_HIT_DISTANCE) {
    light = ThroughFog(light, surface.origin, surface.origin + reflect(-surface.view_direction, surface.normal) * user_data.first_distance);
  }
#endif
  // The share 1: the game's second blur multiplies the water's own, with NVIDIA's material too.
  reflection[pixel] = StoredHalf(float4(light, 1.f));
  specular_hit_distance[pixel] = user_data.first_distance;
  // Not occluded, as the reflections' whole form leaves it; one of the two is a null view (rt_path.hlsli StoreOpen).
  specular_occlusion[pixel] = 1.f;
  specular_open[pixel] = 1.f;
  if (!PT_PSR_ON) return;
  // For rr_psr.hlsl, over what the paths left of the surface below: minus the stamp marks the water's. Its own motion, depth, normal and
  // hit distance stay Ray Reconstruction's, so the planes hold the two layers' weights and colours instead (RTXPT's :366-452). A mirrored
  // sky brings its weight without colours (:415-437), and is light without noise, RTXPT's stable radiance (PathTracer.hlsli:141-142): the
  // light the picture gets from it, the way's share on it, squeezed below 1 by its brightest channel (Shaders/PathTracer/Utils/
  // Utils.hlsli:97-102 ReinhardMax) and its root taken, goes along for the matte colour (:348-357), with a mark in the motion's y.
  // No exposure, as there.
  const float n_dot_v = dot(PixelNormal(pixel, positions[pixel]), surface.view_direction);
  const float3 share = WaterShare(f0, n_dot_v);
#if defined(MUTANT_WATER_SKY_COLOURED)
  const bool sky = false;  // tests only
  const bool seen = true;
  user_data.psr.albedo = 0xFFFFFFFFu;
#else
#if defined(MUTANT_WATER_SKY_BARE)
  const bool sky = false;  // tests only: no colour of the sky at all
#else
  const bool sky = user_data.first_distance == SKY_HIT_DISTANCE;
#endif
  const bool seen = sky || user_data.psr.recorded;
#endif
  if (sky) {
#if defined(MUTANT_WATER_SKY_WHOLE)
    const float3 stable = light;  // tests only: the way's share left out
#else
    const float3 stable = share * light;
#endif
    const uint3 colour = uint3(sqrt(stable / (max(stable.r, max(stable.g, stable.b)) + 1.f)) * float3(2047.f, 2047.f, 1023.f) + 0.5f);
    user_data.psr.albedo = colour.r | (colour.g << 11) | (colour.b << 22);
    user_data.psr.specular_albedo = 0u;
    user_data.psr.roughness = 0.f;
  }
  pt_psr_motion[pixel] = float4(dot(share, 1.f / 3.f), sky ? 1.f : 0.f, 0.f, -PT_PSR_STAMP);
  pt_psr_normal[pixel] = float4(RrSpecularAlbedo(f0, WATER_GUIDE_ROUGHNESS, n_dot_v), seen ? user_data.psr.roughness : 0.f);
  pt_psr_albedo[pixel] = seen ? user_data.psr.albedo : 0u;
  pt_psr_specular[pixel] = seen ? user_data.psr.specular_albedo : 0u;
}
