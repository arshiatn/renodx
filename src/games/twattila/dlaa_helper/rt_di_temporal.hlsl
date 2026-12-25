/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Path-Traced Torch Light's temporal pass (PT DI step 4c): each DI pixel's initial reservoir merged with the last
// trace's shading reservoir where that trace saw the same surface (RTXDI's DITemporalResampling: the pixel reprojected
// by the last trace's camera, nine tries around it and a fallback, the light indices by light_maps; the bias
// correction's ray from the history's surface, in the last trace's scene where the host keeps it), into
// DI_TEMPORAL_ARRAY; without history (DI_HISTORY) the initial one as it is. NVIDIA's RTXDI-Library 3.2 (NVIDIA RTX SDKs
// License; rt_rtxdi_bridge.hlsli).
// This software contains source code provided by NVIDIA Corporation.
// Build (build.ps1, RTXDI builds): dxc -T cs_6_5 -D PATH_DI -D PATH_REGIR -I <RTXDI>\Include -Fh rt_di_temporal.h
// -Vn RT_DI_TEMPORAL; with -T cs_6_9 -D OPACITY_MICROMAPS -Vn RT_DI_TEMPORAL_OMM.
#define TW_POINT_LIGHT_PARTS
#define LAST_SCENE_PASS
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_light_tiles.hlsli"
#include "./rt_di_surface.hlsli"
#include "./rt_rtxdi_bridge.hlsli"
#include "Rtxdi/DI/TemporalResampling.hlsli"
// RTXDI's boiling filter at the end of the temporal pass [NV: RTXDI FullSample DI\TemporalResampling.hlsl:75-80; RTXPT
// RTXDI\TemporalResampling.hlsl:90-95], its 8 x 8 group (this pass's).
#define RTXDI_ENABLE_BOILING_FILTER
#define RTXDI_BOILING_FILTER_GROUP_SIZE 8
#include "Rtxdi/DI/BoilingFilter.hlsli"

// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/DI/TemporalResampling.hlsl:28 the temporal pass:
// the initial reservoir resampled with the last trace's.
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID, uint index : SV_GroupIndex) {
  SceneRayFlags();
  // FullSample's order (TemporalResampling.hlsl:56-84): every thread reaches the boiling filter's barriers, a pixel off
  // the screen or without a DI surface (RAB_GetGBufferSurface's empty one) with an empty reservoir.
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(id.xy), false);
  di_today = surface;
  const RTXDI_ReservoirBufferParameters reservoirs = DiReservoirParameters();
  RTXDI_DIReservoir reservoir = RTXDI_EmptyDIReservoir();
  if (RAB_IsSurfaceValid(surface)) {
    reservoir = RTXDI_LoadDIReservoir(reservoirs, id.xy, DI_INITIAL_ARRAY);
    if ((di_flags & (DI_HISTORY | DI_NO_TEMPORAL)) == DI_HISTORY) {
      RTXDI_RandomSamplerState rng = RabSampler(uint4(id.xy, frame, DIM_DI_TEMPORAL));
      const RTXDI_DITemporalResamplingParameters history = DiTemporalParameters(id.xy, surface, rng);
      int2 temporal_pixel;
      RAB_LightSample picked = RAB_EmptyLightSample();
      reservoir = RTXDI_DITemporalResampling(id.xy, surface, reservoir, rng, DiRuntimeParameters(), reservoirs, DiMotion(id.xy, surface),
                                             DI_HISTORY_ARRAY, history, temporal_pixel, picked);
    }
  }
  // In every temporal-pass frame, history or not (FullSample filters each frame its temporal pass runs; its spatial-only
  // mode, our DI_NO_TEMPORAL, has none). The wave test is uniform, before the barriers. [OURS: (a) RTXDI's filter sizes
  // its sums for waves of 32 lanes or more (Utils\BoilingFilter.hlsli :18-21, slot = thread / lanes :42) and has no
  // form below; narrower waves (Intel at 8 / 16, WARP) keep today's reservoirs (ATN 12-12, Q2; D-1: one layout-free
  // reduction)]
  if ((di_flags & DI_NO_TEMPORAL) == 0u && di_settings.boilingFilterParams.enableBoilingFilter != 0u && WaveGetLaneCount() >= RTXDI_BOILING_FILTER_MIN_LANE_COUNT) {
    RTXDI_BoilingFilter(uint2(index % 8u, index / 8u), di_settings.boilingFilterParams.boilingFilterStrength, reservoir);
  }
  // Every thread stores, a pixel without a DI surface its empty reservoir [NV: RTXDI FullSample DI\TemporalResampling.hlsl:84]
  // (a thread past the screen's edge its padding: the reservoirs' blocks are 16 x 16 pixels, RTXDI_RESERVOIR_BLOCK_SIZE).
  RTXDI_StoreDIReservoir(reservoir, reservoirs, id.xy, DI_TEMPORAL_ARRAY);
}
