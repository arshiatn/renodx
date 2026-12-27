/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The torches on a solid thing the game draws forward over its finished light (missiles, soldiers and siege engines that fade), from that
// thing's own place in the same frame (rt_d3d12.hpp Late, layer 1): the ground's lights and settings, and of its passes the first and the
// last. No reuse over frames or pixels: the memory at the pixel is the ground's behind it [NV: RTXDI FullSample
// ShadeSecondarySurfaces.hlsl:97-137, a surface the G-buffer does not hold: initial samples, then the exact ray; dxvk-remix
// integrator_direct.slangh:497-520, RTXDI on the primary surface alone, every other one a pick and its ray; RTXPT 303b408
// PathTracerNEE.hlsli:315-357, direct light at every vertex]. In a frame whose torches NEE-AT picks: rt_neeat_first.hlsl's LATE_SURFACE build.
// The noise as it comes: Ray Reconstruction cleans the finished picture. NVIDIA's RTXDI-Library 3.2 (NVIDIA RTX SDKs License;
// rt_rtxdi_bridge.hlsli). This software contains source code provided by NVIDIA Corporation.
// Build (build.ps1, RTXDI builds): dxc -T cs_6_5 -D PATH_DI -D LATE_SURFACE -D PATH_REGIR -I <RTXDI>\Include.
#define SMOKE_READ
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_light_tiles.hlsli"
#include "./rt_di_surface.hlsli"
#include "./rt_rtxdi_bridge.hlsli"
#include "./rt_late_torches.hlsli"

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
  SceneRayFlags();
  if (id.x >= width || id.y >= height) return;
  const RAB_Surface surface = LateTorchSurface(id.xy);
  if (!RAB_IsSurfaceValid(surface)) return;
  const RTXDI_DIInitialSamplingParameters parameters = di_settings.initialSamplingParams;
  RTXDI_RandomSamplerState rng = RabSampler(uint4(id.xy, frame, DIM_LATE_TORCHES));
  // The cell's jitter shared by a block of pixels, as rt_di_initial.hlsli's. Without cells the preset's pick is even over the list.
  RTXDI_RandomSamplerState tile_rng = RabSampler(uint4(id.xy / RTXDI_TILE_SIZE_IN_PIXELS, frame, DIM_LATE_TORCHES + 2u));
  RAB_LightSample last_candidate;  // not the pick's (rt_di_initial.hlsli)
  const RTXDI_DIReservoir reservoir = RTXDI_SampleLocalLights(rng, tile_rng, surface, parameters, RTXDI_ComputeInitialSamplingMisData(parameters),
                                                              parameters.localLightSamplingMode, RegirLights(), RegirLightTiles(), regir, last_candidate);
  float3 light = 0.f;
  if (RTXDI_IsValidDIReservoir(reservoir)) {
    const RAB_LightSample light_sample =
        RAB_SamplePolymorphicLight(RAB_LoadLightInfo(RTXDI_GetDIReservoirLightIndex(reservoir), false), surface, RTXDI_GetDIReservoirSampleUV(reservoir));
    float weight = RTXDI_GetDIReservoirInvPdf(reservoir);
    if (weight > 0.f && RAB_GetConservativeVisibility(surface, light_sample)) {
      const DiLocalLight torch = DiLightOf(light_sample.light, false);
      weight *= TorchSmokeLeft(surface.origin, light_sample.position, uint4(id.xy, frame, DIM_LATE_TORCHES + 8u));
      weight *= TorchFogLeft(torch.real, light_sample.position, surface.position);
      // As the ground's (rt_di_shade.hlsl): each lobe of a real torch is cut alone [NV: dxvk-remix integrator_direct.slangh:556-559].
      float3 matte, shine;
      light = DiLight(surface.texel, surface.position, torch, light_sample.position, matte, shine) * weight;
      if (torch.real) {
        light = TorchSampleKept(matte * TwPointLightMatteColour(DiLightSurface(surface.texel, surface.position)) * weight) + TorchSampleKept(shine * weight);
      }
    }
  }
  StoreLateTorches(id.xy, surface, light);
}
