/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's parts 12-17, 19, 23-26 and 29: the helper's own functions on the test's inputs, a case a build (PROBE_*), each result
// where tests.cpp reads it.
#if defined(PROBE_LAST_SCENE)
#define LAST_SCENE_PASS
#define PROBE_BIAS_RAY
#endif
#if defined(PROBE_TORCH)
#include "../../src/games/twattila/dlaa_helper/rt_path.hlsli"
#else
#include "../../src/games/twattila/dlaa_helper/rt_scene.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_camera.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_light_tiles.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_di_surface.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_rtxdi_bridge.hlsli"
#endif

RWStructuredBuffer<float4> probe_in : register(u0, space9);   // two a thread
RWStructuredBuffer<float4> probe_out : register(u1, space9);

#if defined(PROBE_TORCH)
// TorchLight (rt_path.hlsli) at a point, frame after frame (from 1), summed by block of BLOCK_FRAMES frames: a block's
// (sum, sum of squares, the exact light: every light's LightArriving where its ray gets through, frame 1 alone). PROBE_LIST: the
// lights of the whole list (else b4's: a repository without one).
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint points;
  uint stride;
  probe_in.GetDimensions(points, stride);
  points /= 2u;
  if (id.x >= points) return;
  SceneRayFlags();
  const float3 surface = probe_in[id.x * 2u].xyz;
  const float3 normal = probe_in[id.x * 2u + 1u].xyz;
  const float light = Luminance(TorchLight(surface, normal, uint4(id.xy, frame, DIM_PROBE_LIGHTS)));
  float exact = 0.f;
  if (frame == 1u) {
    [loop]
#if defined(PROBE_LIST)
    for (uint index = 0u; index < listed_lights; ++index) {
#else
    for (uint index = 0u; index < light_count; ++index) {
#endif
      float3 direction;
      float light_distance;
#if defined(PROBE_LIST)
      const float arriving = Luminance(ListedLightArriving(index, surface, normal, direction, light_distance));
#else
      const float arriving = Luminance(LightArriving(index, surface, normal, direction, light_distance));
#endif
      if (arriving > 0.f && !NEE_OCCLUDED(surface, direction, VisibilityReach(light_distance, REUSE_RAY_OFFSET), NO_GRASS_SMOKE)) exact += arriving;
    }
  }
  probe_out[((frame - 1u) / BLOCK_FRAMES) * points + id.x] += float4(light, light * light, exact, 0.f);
}
#elif defined(PROBE_FIRST_SURFACES)
// Every STEP-th pixel's light as rt_di_shade makes it from the spatial pass's reservoir, summed by block of BLOCK_FRAMES frames
// from FIRST_FRAME: (sum, sum of squares, the exact light: every torch's DiLight where its ray gets through, FIRST_FRAME
// alone, the reservoirs' M).
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint2 measured = uint2(width, height) / STEP;
  if (any(id.xy >= measured)) return;
  SceneRayFlags();
  const uint2 pixel = id.xy * STEP + STEP / 2u;
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  const RTXDI_DIReservoir reservoir = RTXDI_LoadDIReservoir(DiReservoirParameters(), pixel, DI_SHADE_ARRAY);
  float light = 0.f;
  if (RTXDI_IsValidDIReservoir(reservoir)) {
    const RAB_LightInfo picked = RAB_LoadLightInfo(RTXDI_GetDIReservoirLightIndex(reservoir), false);
    const RAB_LightSample light_sample = RAB_SamplePolymorphicLight(picked, surface, RTXDI_GetDIReservoirSampleUV(reservoir));
    const float weight = RTXDI_GetDIReservoirInvPdf(reservoir);
    if (light_sample.light != RTXDI_InvalidLightIndex && weight > 0.f && RAB_GetConservativeVisibility(surface, light_sample)) {
      light = Luminance(DiLight(surface.texel, surface.position, DiLightOf(light_sample.light, false), light_sample.position)) * weight;
    }
  }
  float exact = 0.f;
  if (frame == FIRST_FRAME) {
    [loop]
    for (uint torch = 0u; torch < listed_lights; ++torch) {
      const DiLocalLight lit = DiLightOf(torch, false);
      const float arriving = Luminance(DiLight(surface.texel, surface.position, lit, lit.place.xyz));
      if (arriving > 0.f && DiVisible(surface.origin, lit.place.xyz)) exact += arriving;
    }
  }
  probe_out[((frame - FIRST_FRAME) / BLOCK_FRAMES) * measured.x * measured.y + id.y * measured.x + id.x] += float4(light, light * light, exact, reservoir.M);
}
#else
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint inputs;
  uint stride;
  probe_in.GetDimensions(inputs, stride);
  if (id.x >= inputs / 2u) return;
  const float4 first = probe_in[id.x * 2u];
  const float4 second = probe_in[id.x * 2u + 1u];
#if defined(PROBE_VOLUME)
  // (the volume's centre, its radius), (the light).
  probe_out[id.x] = RAB_GetLightTargetPdfForVolume(RAB_LoadLightInfo((uint)second.x, false), first.xyz, first.w);
#elif defined(PROBE_SPHERE)
  // (the surface's ray origin, uv.x), (the light, uv.y).
  RAB_Surface surface = RAB_EmptySurface();
  surface.origin = first.xyz;
  const RAB_LightSample light_sample = RAB_SamplePolymorphicLight(RAB_LoadLightInfo((uint)second.x, false), surface, float2(first.w, second.y));
  probe_out[id.x] = float4(light_sample.position, RAB_LightSampleSolidAnglePdf(light_sample));
#elif defined(PROBE_MATERIALS)
  // Two light surface texels.
  RAB_Surface a = RAB_EmptySurface();
  RAB_Surface b = RAB_EmptySurface();
  a.texel = asuint(first);
  b.texel = asuint(second);
  probe_out[id.x] = RAB_AreMaterialsSimilar(RAB_GetMaterial(a), RAB_GetMaterial(b)) ? 1.f : 0.f;
#elif defined(PROBE_NEIGHBOUR)
  // A pixel, in the picture or past its edge.
  probe_out[id.x] = float4(RAB_ClampSamplePositionIntoView(int2(first.xy), false), 0.f, 0.f);
#elif defined(PROBE_BIAS_RAY)
  // The current and the previous surface's ray origins; the light 0's centre.
  SceneRayFlags();
  RAB_Surface current = RAB_EmptySurface();
  RAB_Surface previous = RAB_EmptySurface();
  current.origin = first.xyz;
  previous.origin = second.xyz;
  RAB_LightSample light_sample = RAB_EmptyLightSample();
  light_sample.position = lights[0].xyz;
  light_sample.light = 0u;
  probe_out[id.x] = RAB_GetTemporalConservativeVisibility(current, previous, light_sample) ? 1.f : 0.f;
#elif defined(PROBE_LAST_LIGHT)
  // A light of the last trace's: its place and reach, or its colour and falloff.
  const DiLocalLight last = DiLightOf((uint)first.x, true);
  probe_out[id.x] = (first.y == 0.f) ? last.place : float4(last.colour, last.linear_falloff ? 1.f : 0.f);
#elif defined(PROBE_PARAMETERS)
  const RTXDI_DISpatialResamplingParameters parameters = DiSpatialParameters();
  const float4 values[3] = {
      float4(parameters.numSamples, parameters.numDisocclusionBoostSamples, parameters.targetHistoryLength, parameters.discountNaiveSamples),
      float4(parameters.neighborOffsetSamplingMode, parameters.biasCorrectionMode, parameters.enableMaterialSimilarityTest, DI_HISTORY_FRAMES),
      float4(parameters.samplingRadius, parameters.depthThreshold, parameters.normalThreshold, 0.f)};
  probe_out[id.x] = values[min(id.x, 2u)];
#elif defined(PROBE_HISTORY_TESTS)
  // (a pixel of the floor), (its light surface's normal).
  const uint2 pixel = uint2(first.xy);
  RAB_Surface surface = RAB_EmptySurface();
  surface.position = positions[pixel].xyz;
  surface.depth = positions[pixel].w;
  surface.normal = second.xyz;
  const RTXDI_DITemporalResamplingParameters parameters = DiTemporalParameters(pixel, surface);
  probe_out[id.x] = float4(parameters.depthThreshold, parameters.normalThreshold, parameters.maxHistoryLength, 0.f);
#endif
}
#endif
