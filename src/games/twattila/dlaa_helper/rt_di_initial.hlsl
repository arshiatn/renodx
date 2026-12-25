/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Path-Traced Torch Light's first pass (PT DI step 4c; a trace that ran rt_lights' LIGHTS_DI build): each DI pixel's
// initial reservoir (rt_di_initial.hlsli) into DI_INITIAL_ARRAY. NVIDIA's RTXDI-Library 3.2 (NVIDIA RTX SDKs License;
// rt_rtxdi_bridge.hlsli). This software contains source code provided by NVIDIA Corporation.
// Build (build.ps1, RTXDI builds): dxc -T cs_6_5 -D PATH_DI -D PATH_REGIR -I <RTXDI>\Include -Fh rt_di_initial.h
// -Vn RT_DI_INITIAL; with -T cs_6_9 -D OPACITY_MICROMAPS -Vn RT_DI_INITIAL_OMM.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_light_tiles.hlsli"
#include "./rt_di_surface.hlsli"
#include "./rt_rtxdi_bridge.hlsli"
#include "./rt_di_initial.hlsli"

// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/DI/GenerateInitialSamples.hlsl:22 the initial pass:
// the pixel's surface, its sampled reservoir, stored.
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  SceneRayFlags();
  if (id.x >= width || id.y >= height) return;
  RAB_Surface surface = RAB_GetGBufferSurface(int2(id.xy), false);
  // A pixel without a DI surface stores an empty reservoir [NV: RTXDI FullSample DI\GenerateInitialSamples.hlsl:52].
  if (!RAB_IsSurfaceValid(surface)) {
    RTXDI_StoreDIReservoir(RTXDI_EmptyDIReservoir(), DiReservoirParameters(), id.xy, DI_INITIAL_ARRAY);
    return;
  }
  // The pixel's rays start where rt_lights' do: where the draw gave its place and its triangle's normal that place is kept (w 1) and each ray takes its own
  // step from it (rt_scene.hlsli RayStart), the sun's too; elsewhere off a planar surface along the normal from the depth, else toward the camera [OURS, by the game: a place from its 24-bit
  // depth lies before or behind its triangle] (past a hidden shape with Rays Start Past Hidden Shapes), stored for every DI pass that loads this surface,
  // as its own or as a neighbour, this trace or the next (B1). Ours: kept as a half-float offset (8 bytes a pixel; at
  // most ~0.7 mm off for StartPast's 1.5 m, under SurfaceOffset's 3 mm) and used rounded here too, so every pass's
  // origin is the same float.
  const float4 position = float4(surface.position, surface.depth);
  const float3 normal = SurfaceNormal(int2(id.xy), position);
  const float4 start_place = StartPlace(position);
  surface.face = DrawnFaceAt(int2(id.xy), start_place);
  const bool at_place = any(surface.face.normal != 0.f);
  float3 start;
  if (at_place) {
    start = PastHidden(start_place);
    surface.face.lift = LiftOf(id.xy, false, surface.face, start - start_place.xyz);
  } else {
    start = StartPast(RayOrigin(start_place, normal, Planar(int2(id.xy), position, normal)), start_place);
  }
  // On drawn ground the offset is metres (StartPlace) and its rounding past LeavingOrigin's step: that far off along the normal first.
  if (OnTracedGround(start_place)) start += normal * (length(start - position.xyz) * (1.f / 1024.f));
  const float3 offset = f16tof32(f32tof16(start - position.xyz));
  di_origin[DiParity()][id.xy] = float4(offset, at_place ? 1.f : 0.f);
  surface.origin = position.xyz + offset;
  if ((di_flags & DI_SUN) != 0u) {
    float3 sun_start = start;
    if (!at_place) sun_start = PixelSunStart(start_place, normal, sun[uint2(0, 0)].xyz);
    if (OnTracedGround(start_place)) sun_start += normal * (length(sun_start - position.xyz) * (1.f / 1024.f));
    const float3 sun_offset = f16tof32(f32tof16(sun_start - position.xyz));
    di_sun_origin[DiParity()][id.xy] = float4(sun_offset, 0.f);
    surface.sun_origin = position.xyz + sun_offset;
  }
  RTXDI_RandomSamplerState rng = RabSampler(uint4(id.xy, frame, DIM_DI_INITIAL));
  RAB_LightSample picked;
  RTXDI_StoreDIReservoir(DiInitialSample(id.xy, surface, rng, picked), DiReservoirParameters(), id.xy, DI_INITIAL_ARRAY);
}
