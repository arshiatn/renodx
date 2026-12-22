/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's parts 12-17, 19, 24 and 25: the helper's own functions on the test's inputs, a case a build (PROBE_*), each result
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
// (sum, sum of squares, the exact light: every light's LightArriving where its ray gets through, frame 1 alone).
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
    for (uint index = 0u; index < light_count; ++index) {
      float3 direction;
      float light_distance;
      const float arriving = Luminance(LightArriving(index, surface, normal, direction, light_distance));
      if (arriving > 0.f && !NEE_OCCLUDED(surface, direction, light_distance - min(LIGHT_CLEARANCE, 0.5f * light_distance), NO_GRASS_SMOKE)) exact += arriving;
    }
  }
  probe_out[((frame - 1u) / BLOCK_FRAMES) * points + id.x] += float4(light, light * light, exact, 0.f);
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
