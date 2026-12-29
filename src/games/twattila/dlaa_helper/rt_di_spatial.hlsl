/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Path-Traced Torch Light's spatial pass (PT DI step 4c): each DI pixel's temporal reservoir merged with its DI
// neighbours' within 32 pixels (RTXDI's DISpatialResampling by rt_rtxdi_bridge.hlsli DiSpatialParameters: eight on a short
// history, similar materials; ray-traced bias correction from each neighbour), into DI_SHADE_ARRAY (the shading's, and the
// next trace's history). NVIDIA's RTXDI-Library 3.2 (NVIDIA RTX SDKs License; rt_rtxdi_bridge.hlsli). This software
// contains source code provided by NVIDIA Corporation.
// Build (build.ps1, RTXDI builds): dxc -T cs_6_5 -D PATH_DI -D PATH_REGIR -I <RTXDI>\Include -Fh rt_di_spatial.h
// -Vn RT_DI_SPATIAL; with -T cs_6_9 -D OPACITY_MICROMAPS -Vn RT_DI_SPATIAL_OMM.
#define TW_POINT_LIGHT_PARTS
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_light_tiles.hlsli"
#include "./rt_di_surface.hlsli"
#include "./rt_rtxdi_bridge.hlsli"
#include "Rtxdi/DI/SpatialResampling.hlsli"

// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/DI/SpatialResampling.hlsl:22 the spatial pass: the
// temporal output resampled with its neighbours, stored.
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
  SceneRayFlags();
  if (id.x >= width || id.y >= height) return;
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(id.xy), false);
  const RTXDI_ReservoirBufferParameters reservoirs = DiReservoirParameters();
  // A pixel without a DI surface stores an empty reservoir [NV: RTXDI FullSample DI\SpatialResampling.hlsl:53].
  RTXDI_DIReservoir reservoir = RTXDI_EmptyDIReservoir();
  if (RAB_IsSurfaceValid(surface)) {
    reservoir = RTXDI_LoadDIReservoir(reservoirs, id.xy, DI_TEMPORAL_ARRAY);
    if ((di_flags & DI_NO_SPATIAL) == 0u) {
      RTXDI_RandomSamplerState rng = RabSampler(uint4(id.xy, frame, DIM_DI_SPATIAL));
      RAB_LightSample picked = RAB_EmptyLightSample();
      reservoir = RTXDI_DISpatialResampling(id.xy, surface, reservoir, rng, DiRuntimeParameters(), reservoirs, DI_TEMPORAL_ARRAY, DiSpatialParameters(),
                                            picked);
    }
  }
  RTXDI_StoreDIReservoir(reservoir, reservoirs, id.xy, DI_SHADE_ARRAY);
}
