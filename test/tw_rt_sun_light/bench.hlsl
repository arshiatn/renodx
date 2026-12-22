/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Drives NVIDIA's RTXDI-Library b67f61c, unmodified (NVIDIA RTX SDKs License; the maintainer's local copy, never in this
 * repository). This software contains source code provided by NVIDIA Corporation.
 */

// The plane bench: RTXDI's direct-light passes over a flat plane whose light is known by formula (tests.cpp). The bridge
// below is the bench's own. The sun's disk is uv, evenly; a pixel sees the part uv.x < share of it.
//   conservative ray: that part. Exact ray: that part, and no leaf at the pixel.
// The sky is even, over the plane's upper half, always seen; 0 when the scene has none.
#include "Rtxdi/RtxdiParameters.h"
#include "Rtxdi/DI/ReSTIRDIParameters.h"
#include "Rtxdi/Utils/RandomSamplerState.hlsli"
#include "Rtxdi/Utils/RandomSamplerPerPassSeeds.hlsli"
#include "Rtxdi/Utils/Math.hlsli"

struct WorldPixel {
  float3 normal;
  float share;
  uint leaf;
  uint3 pad;
};

struct Sums {
  float sun;  // K = V x W
  float sun_squared;
  float light;  // the pixel's light, sun and sky
  float light_squared;
  float sky;
  float sun_least;
  float sun_most;
  float pad;
};

cbuffer Bench : register(b0) {
  RTXDI_RuntimeParameters runtime;
  RTXDI_ReservoirBufferParameters reservoirs;
  RTXDI_DIBufferIndices arrays;
  RTXDI_DIInitialSamplingParameters initial;
  RTXDI_DITemporalResamplingParameters temporal;
  RTXDI_BoilingFilterParameters boiling;
  RTXDI_DISpatialResamplingParameters spatial;
  RTXDI_ShadingParameters shading;
  float3 sun_direction;
  float sun_light;
  float sky_radiance;
  uint one_ray_kind;  // every ray is the exact one (RTXPT's IntroSample)
  uint drop_blocked;  // the final ray's blocked light leaves the memory
  uint first_of_block;
  uint band_width;  // a hard shadow that walks to the right, 0: none
  uint band_place;  // its left side in this frame
  uint band_place_last;  // in the frame before (a planted fault: two before)
  uint last_scene;  // the ray at last frame's pixel asks last frame's scene (FullSample), else this frame's (RTX Remix)
};

RWStructuredBuffer<RTXDI_PackedDIReservoir> reservoir_buffer : register(u0);
RWStructuredBuffer<Sums> sums : register(u1);
StructuredBuffer<WorldPixel> world : register(t0);
Buffer<float2> neighbour_offsets : register(t1);

#define RTXDI_LIGHT_RESERVOIR_BUFFER  reservoir_buffer
#define RTXDI_NEIGHBOR_OFFSETS_BUFFER neighbour_offsets

static const int2 SIZE = int2(512, 256);
static const uint SUN = 32768;  // rt_light_list.hpp's places
static const uint SKY = 32769;
static const float PI = 3.14159265f;

struct RAB_Material {
  uint kind;
};

struct RAB_Surface {
  float3 normal;
  float share;
  float share_last;  // in last frame's scene
  bool leaf;
  bool valid;
};

struct RAB_LightInfo {
  uint light;
};

struct RAB_LightSample {
  float3 direction;
  float radiance;
  float solid_angle_pdf;
  float disk;  // the sun's uv.x as the memory keeps it
  bool sky;
};

RAB_Material RAB_GetMaterial(RAB_Surface surface) { return (RAB_Material)0; }
bool RAB_AreMaterialsSimilar(RAB_Material a, RAB_Material b) { return true; }
RAB_Surface RAB_EmptySurface() { return (RAB_Surface)0; }
RAB_LightInfo RAB_EmptyLightInfo() { return (RAB_LightInfo)0; }
RAB_LightSample RAB_EmptyLightSample() { return (RAB_LightSample)0; }
bool RAB_IsSurfaceValid(RAB_Surface surface) { return surface.valid; }
float3 RAB_GetSurfaceWorldPos(RAB_Surface surface) { return 0.f; }
float3 RAB_GetSurfaceNormal(RAB_Surface surface) { return surface.normal; }
float RAB_GetSurfaceLinearDepth(RAB_Surface surface) { return 1.f; }

float BandShare(int x, uint place) { return ((uint(x) + uint(SIZE.x) - place) % uint(SIZE.x) < band_width) ? 0.f : 1.f; }

RAB_Surface RAB_GetGBufferSurface(int2 pixel, bool previous) {
  RAB_Surface surface = RAB_EmptySurface();
  if (any(pixel < 0) || any(pixel >= SIZE)) return surface;
  const WorldPixel here = world[pixel.y * SIZE.x + pixel.x];
  surface.normal = here.normal;
  surface.share = here.share * BandShare(pixel.x, band_place);
  surface.share_last = here.share * BandShare(pixel.x, band_place_last);
  surface.leaf = here.leaf != 0;
  surface.valid = true;
  return surface;
}

// As FullSample's (RAB_SpatialHelpers.hlsli:20-33).
int2 RAB_ClampSamplePositionIntoView(int2 pixel, bool previous) {
  if (pixel.x < 0) pixel.x = -pixel.x;
  if (pixel.y < 0) pixel.y = -pixel.y;
  if (pixel.x >= SIZE.x) pixel.x = 2 * SIZE.x - pixel.x - 1;
  if (pixel.y >= SIZE.y) pixel.y = 2 * SIZE.y - pixel.y - 1;
  return pixel;
}

RAB_LightInfo RAB_LoadLightInfo(uint index, bool previous) {
  RAB_LightInfo info;
  info.light = index;
  return info;
}

int RAB_TranslateLightIndex(uint index, bool current_to_previous) { return int(index); }

float3 SkyDirection(float2 uv) {
  const float across = sqrt(1.f - uv.x * uv.x);
  return float3(across * cos(2.f * PI * uv.y), across * sin(2.f * PI * uv.y), uv.x);
}

RAB_LightSample RAB_SamplePolymorphicLight(RAB_LightInfo info, RAB_Surface surface, float2 uv) {
  // The point as the memory keeps it (Reservoir.hlsli: 16 bits, rounded down); a point that was kept stays where it is.
  uint2 steps = uint2(saturate(uv) * 0xffff);
  steps += uint2(float2(steps + 1u) / float(0xffff) <= uv);
  const float2 kept = float2(steps) / float(0xffff);
  RAB_LightSample result;
  result.sky = info.light == SKY;
  result.direction = result.sky ? SkyDirection(kept) : sun_direction;
  result.radiance = result.sky ? sky_radiance : sun_light;
  result.solid_angle_pdf = result.sky ? (1.f / (2.f * PI)) : 1.f;
#ifndef DISK_SIZE
#define DISK_SIZE 1.f
#endif
  result.disk = mad(kept.x - 0.5f, DISK_SIZE, 0.5f);
  return result;
}

float Light(RAB_LightSample light, RAB_Surface surface) { return light.radiance * max(dot(light.direction, surface.normal), 0.f); }

float RAB_GetLightSampleTargetPdfForSurface(RAB_LightSample light, RAB_Surface surface) {
  float target = Light(light, surface);
#ifdef SUN_TARGET_HALF
  if (!light.sky) target *= 0.5f;
#endif
  return (light.solid_angle_pdf > 0.f) ? (target / light.solid_angle_pdf) : 0.f;
}

float RAB_LightSampleSolidAnglePdf(RAB_LightSample light) { return light.solid_angle_pdf; }
bool RAB_IsAnalyticLightSample(RAB_LightSample light) { return !light.sky; }

void RAB_GetLightDirDistance(RAB_Surface surface, RAB_LightSample light, out float3 direction, out float distance) {
  direction = light.direction;
  distance = 1000.f;
}

bool Exact(RAB_Surface surface, RAB_LightSample light) { return light.sky || (light.disk < surface.share && !surface.leaf); }

#ifdef NEIGHBOUR_RAY_FROM_CENTRE
static RAB_Surface centre = (RAB_Surface)0;  // set by Spatial
#endif

bool RAB_GetConservativeVisibility(RAB_Surface surface, RAB_LightSample light) {
#ifdef NEIGHBOUR_RAY_FROM_CENTRE
  if (centre.valid) surface = centre;
#endif
  if (one_ray_kind != 0) return Exact(surface, light);
  return light.sky || light.disk < surface.share;
}

bool RAB_GetTemporalConservativeVisibility(RAB_Surface surface, RAB_Surface previous_surface, RAB_LightSample light) {
#ifdef HISTORY_RAY_FROM_THIS_SURFACE
  previous_surface = surface;
#endif
  if (last_scene != 0u) previous_surface.share = previous_surface.share_last;
#ifdef HISTORY_RAY_EXACT
  return Exact(previous_surface, light);
#endif
  return RAB_GetConservativeVisibility(previous_surface, light);
}

// The surface ray: cosine around the pixel's normal; below the plane it meets the plane.
float RAB_SurfaceEvaluateBrdfPdf(RAB_Surface surface, float3 direction) { return max(dot(direction, surface.normal), 0.f) / PI; }

bool RAB_SurfaceImportanceSampleBrdf(RAB_Surface surface, inout RTXDI_RandomSamplerState rng, out float3 direction) {
  const float across = sqrt(RTXDI_GetNextRandom(rng));
  const float angle = 2.f * PI * RTXDI_GetNextRandom(rng);
  const float3 tangent = normalize(cross(surface.normal, float3(0.f, 1.f, 0.f)));
  direction = tangent * (across * cos(angle)) + cross(surface.normal, tangent) * (across * sin(angle)) + surface.normal * sqrt(1.f - across * across);
  return dot(direction, surface.normal) > 0.f;
}

bool RAB_TraceRayForLocalLight(float3 origin, float3 direction, float least, float most, out uint light, out float2 uv) {
  light = RTXDI_InvalidLightIndex;
  uv = 0.f;
  return direction.z < 0.f;
}

float RAB_EvaluateLocalLightSourcePdf(uint light) { return 0.f; }
float RAB_EvaluateEnvironmentMapSamplingPdf(float3 direction) { return 1.f; }  // the sky's uv is drawn evenly

float2 RAB_GetEnvironmentMapRandXYFromDir(float3 direction) {
  const float turn = atan2(direction.y, direction.x) / (2.f * PI);
  return float2(saturate(direction.z), (turn < 0.f) ? (turn + 1.f) : turn);
}

#define RTXDI_ENABLE_BOILING_FILTER
#define RTXDI_BOILING_FILTER_GROUP_SIZE 8
// The library gives this a value in DI/SpatialResampling.hlsli only. A program that includes DI/TemporalResampling.hlsli without
// it gets a pass over time that divides by the plain count and asks no ray, whatever the preset says (:194, :213).
// MinimalSample defines it (Shaders/TemporalResampling.hlsl:16); FullSample's DI pass does not (checked b67f61c).
#ifdef TEMPORAL_PLAIN_COUNT
#define RTXDI_ALLOWED_BIAS_CORRECTION RTXDI_BIAS_CORRECTION_OFF
#else
#define RTXDI_ALLOWED_BIAS_CORRECTION RTXDI_BIAS_CORRECTION_RAY_TRACED
#endif
#include "Rtxdi/DI/InitialSampling.hlsli"
#include "Rtxdi/DI/TemporalResampling.hlsli"
#include "Rtxdi/DI/BoilingFilter.hlsli"
#undef RTXDI_ALLOWED_BIAS_CORRECTION
#define RTXDI_ALLOWED_BIAS_CORRECTION RTXDI_BIAS_CORRECTION_RAY_TRACED
#include "Rtxdi/DI/SpatialResampling.hlsli"

// RTXDI_SampleLightsForSurface's steps (InitialSampling.hlsli:605-668) without its torches, the sky drawn evenly in a stream
// of its own after the sun's, as IntroReSTIRDI_Initial.hlsl:106-119 does.
[numthreads(8, 8, 1)]
void Initial(uint2 pixel : SV_DispatchThreadID) {
  RTXDI_RandomSamplerState rng = RTXDI_InitRandomSampler(pixel, runtime.frameIndex, RTXDI_DI_GENERATE_INITIAL_SAMPLES_RANDOM_SEED);
  RTXDI_RandomSamplerState tile_rng = rng;  // not drawn from without presampling
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  RTXDI_LightBufferParameters lights = (RTXDI_LightBufferParameters)0;
  lights.infiniteLightBufferRegion.firstLightIndex = SUN;
  lights.infiniteLightBufferRegion.numLights = 1;
  lights.environmentLightParams.lightPresent = (sky_radiance > 0.f) ? 1u : 0u;
  lights.environmentLightParams.lightIndex = SKY;

  RAB_LightSample picked = RAB_EmptyLightSample();
  RAB_LightSample from_stream = RAB_EmptyLightSample();
  RTXDI_DIReservoir state = RTXDI_EmptyDIReservoir();
  const RTXDI_DIReservoir from_sun = RTXDI_SampleInfiniteLights(rng, surface, initial.numInfiniteLightSamples, lights.infiniteLightBufferRegion, from_stream);
  if (RTXDI_CombineDIReservoirs(state, from_sun, 0.5f, from_sun.targetPdf)) picked = from_stream;
  if (lights.environmentLightParams.lightPresent != 0u) {
    const RTXDI_InitialSamplingMisData balance = RTXDI_ComputeInitialSamplingMisData(initial);
    RTXDI_DIReservoir from_sky = RTXDI_EmptyDIReservoir();
    for (uint index = 0; index < initial.numEnvironmentSamples; ++index) {
      const float first = RTXDI_GetNextRandom(rng);
      const float2 uv = float2(first, RTXDI_GetNextRandom(rng));
      const RAB_LightSample candidate = RAB_SamplePolymorphicLight(RAB_LoadLightInfo(SKY, false), surface, uv);
      const float chance = RTXDI_LightBrdfMisWeight(surface, candidate, 1.f, balance.environmentMapMisWeight, true, balance.brdfMisWeight, initial.brdfCutoff);
      if (RTXDI_StreamSample(from_sky, SKY, uv, RTXDI_GetNextRandom(rng), RAB_GetLightSampleTargetPdfForSurface(candidate, surface), 1.f / chance)) from_stream = candidate;
    }
    RTXDI_FinalizeResampling(from_sky, 1.f, balance.numMisSamples);
    from_sky.M = 1;
    if (RTXDI_CombineDIReservoirs(state, from_sky, RTXDI_GetNextRandom(rng), from_sky.targetPdf)) picked = from_stream;
    const RTXDI_DIReservoir from_surface = RTXDI_SampleBrdf(rng, surface, initial.numBrdfSamples, initial.brdfCutoff, initial.brdfRayMinT, balance, tile_rng, lights, from_stream);
    if (RTXDI_CombineDIReservoirs(state, from_surface, RTXDI_GetNextRandom(rng), from_surface.targetPdf)) picked = from_stream;
  }
  RTXDI_FinalizeResampling(state, 1.f, 1.f);
  state.M = 1;
#ifdef FIRST_PICK_EXACT
  const bool seen = Exact(surface, picked);
#else
  const bool seen = RAB_GetConservativeVisibility(surface, picked);
#endif
  if (initial.enableInitialVisibility != 0u && RTXDI_IsValidDIReservoir(state) && !seen) {
    RTXDI_StoreVisibilityInDIReservoir(state, 0.f, true);
  }
  RTXDI_StoreDIReservoir(state, reservoirs, pixel, arrays.initialSamplingOutputBufferIndex);
}

// FullSample's DI/TemporalResampling.hlsl:33-90, a still camera.
[numthreads(8, 8, 1)]
void Temporal(uint2 pixel : SV_DispatchThreadID, uint2 in_group : SV_GroupThreadID) {
  RTXDI_RandomSamplerState rng = RTXDI_InitRandomSampler(pixel, runtime.frameIndex, RTXDI_DI_TEMPORAL_RESAMPLING_RANDOM_SEED);
  int2 previous_pixel = -1;
  RAB_LightSample picked = RAB_EmptyLightSample();
  RTXDI_DIReservoir state = RTXDI_DITemporalResampling(pixel, RAB_GetGBufferSurface(int2(pixel), false),
                                                       RTXDI_LoadDIReservoir(reservoirs, pixel, arrays.initialSamplingOutputBufferIndex), rng, runtime,
                                                       reservoirs, 0.f, arrays.temporalResamplingInputBufferIndex, temporal, previous_pixel, picked);
  if (boiling.enableBoilingFilter != 0u) RTXDI_BoilingFilter(in_group, boiling.boilingFilterStrength, state);
  RTXDI_StoreDIReservoir(state, reservoirs, pixel, arrays.temporalResamplingOutputBufferIndex);
}

// FullSample's DI/SpatialResampling.hlsl:22-60.
[numthreads(8, 8, 1)]
void Spatial(uint2 pixel : SV_DispatchThreadID) {
  RTXDI_RandomSamplerState rng = RTXDI_InitRandomSampler(pixel, runtime.frameIndex, RTXDI_DI_SPATIAL_RESAMPLING_RANDOM_SEED);
  RAB_LightSample picked = RAB_EmptyLightSample();
#ifdef NEIGHBOUR_RAY_FROM_CENTRE
  centre = RAB_GetGBufferSurface(int2(pixel), false);
#endif
  const RTXDI_DIReservoir state = RTXDI_DISpatialResampling(pixel, RAB_GetGBufferSurface(int2(pixel), false),
                                                            RTXDI_LoadDIReservoir(reservoirs, pixel, arrays.spatialResamplingInputBufferIndex), rng, runtime,
                                                            reservoirs, arrays.spatialResamplingInputBufferIndex, spatial, picked);
  RTXDI_StoreDIReservoir(state, reservoirs, pixel, arrays.spatialResamplingOutputBufferIndex);
}

// FullSample's DI/ShadeSamples.hlsl:35-80 with ShadingHelpers.hlsli:56-118, and the read-outs.
[numthreads(8, 8, 1)]
void Shade(uint2 pixel : SV_DispatchThreadID) {
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  RTXDI_DIReservoir state = RTXDI_LoadDIReservoir(reservoirs, pixel, arrays.shadingInputBufferIndex);
  float sun = 0.f;
  float sky = 0.f;
  float light = 0.f;
  if (RTXDI_IsValidDIReservoir(state)) {
    const RAB_LightSample kept = RAB_SamplePolymorphicLight(RAB_LoadLightInfo(RTXDI_GetDIReservoirLightIndex(state), false), surface, RTXDI_GetDIReservoirSampleUV(state));
    float3 seen = 0.f;
    bool reused = false;
    if (shading.reuseFinalVisibility != 0u) {
      RTXDI_VisibilityReuseParameters reuse;
      reuse.maxAge = shading.finalVisibilityMaxAge;
      reuse.maxDistance = shading.finalVisibilityMaxDistance;
      reused = RTXDI_GetDIReservoirVisibility(state, reuse, seen);
    }
    if (!reused) {
      seen = Exact(surface, kept) ? 1.f : 0.f;
      RTXDI_StoreVisibilityInDIReservoir(state, seen, drop_blocked != 0u);
    }
    const float arrives = seen.x * RTXDI_GetDIReservoirInvPdf(state) / kept.solid_angle_pdf;
    light = arrives * Light(kept, surface);
    if (kept.sky) {
      sky = light;
    } else {
      sun = arrives;
    }
    if (!reused) RTXDI_StoreDIReservoir(state, reservoirs, pixel, arrays.shadingInputBufferIndex);
  }
  // A walking shadow is read out in its own columns: 0 is its left side.
  const uint index = pixel.y * SIZE.x + ((band_width != 0u) ? ((pixel.x + SIZE.x - band_place) % SIZE.x) : pixel.x);
  Sums total = (Sums)0;
  total.sun_least = 1e30f;
  if (first_of_block == 0u) total = sums[index];
  total.sun += sun;
  total.sun_squared += sun * sun;
  total.light += light;
  total.light_squared += light * light;
  total.sky += sky;
  total.sun_least = min(total.sun_least, sun);
  total.sun_most = max(total.sun_most, sun);
  sums[index] = total;
}
