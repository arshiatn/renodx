/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The torches on a solid thing the game draws forward over its finished light (missiles, soldiers and siege engines that fade), from that
// thing's own place in the same frame (rt_d3d12.hpp Late, layer 1), as NVIDIA lights a surface that the G-buffer does not hold: the ground's
// first picks, then the finished picks of the ground beside it where that is like it, then the exact ray [NV: RTXDI FullSample
// ShadeSecondarySurfaces.hlsl:97-137, its reuse (:105-124) on in the presets Medium, Unbiased and Ultra, UserInterface.cpp:236, :261, :287].
// Where the ground is another place its picks do not count: RTXDI's own test of depth and normal, which RTX Remix lacks (dxvk-remix
// integrator_direct.slangh:497-520: no reuse there, for another place's lights are poor ones). No memory over frames.
// In a frame whose torches NEE-AT picks: rt_neeat_first.hlsl's LATE_SURFACE build.
// The noise as it comes: Ray Reconstruction cleans the finished picture. NVIDIA's RTXDI-Library 3.2 (NVIDIA RTX SDKs License;
// rt_rtxdi_bridge.hlsli). This software contains source code provided by NVIDIA Corporation.
// Build (build.ps1, RTXDI builds): dxc -T cs_6_5 -D PATH_DI -D LATE_SURFACE -D PATH_REGIR -I <RTXDI>\Include.
#define SMOKE_READ
#define DI_CONSERVATIVE  // the reuse asks as the ground's picks were asked (rt_di_spatial's build); the last ray is DiVisibleExact
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_light_tiles.hlsli"
#include "./rt_di_surface.hlsli"
#include "./rt_rtxdi_bridge.hlsli"
#include "./rt_late_torches.hlsli"
#include "Rtxdi/DI/SpatialResampling.hlsli"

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
  RTXDI_DIReservoir reservoir = RTXDI_SampleLocalLights(rng, tile_rng, surface, parameters, RTXDI_ComputeInitialSamplingMisData(parameters),
                                                        parameters.localLightSamplingMode, RegirLights(), RegirLightTiles(), regir, last_candidate);
  if ((di_flags & DI_NO_SPATIAL) == 0u) {
    // The second surface's own settings [NV: RTXDI FullSample UserInterface.cpp:262-264 Unbiased's, :288-290 Ultra's, told apart by the ground's
    // count, LightingPasses.cpp:66-72 the rest]: two neighbours, for its 1 gets even by the table's quadrants (:333-335), and a ray from each.
    // Not with the sun in the ground's memory (rt_d3d12.hpp Di).
    RTXDI_DISpatialResamplingParameters beside = di_settings.spatialResamplingParams;
    beside.samplingRadius = (beside.numSamples >= 4u) ? 4.f : 1.f;
    beside.numSamples = 2u;
    beside.numDisocclusionBoostSamples = 0u;
    beside.targetHistoryLength = 0u;
    beside.normalThreshold = 0.9f;
    beside.enableMaterialSimilarityTest = 0u;
    reservoir = RTXDI_DISpatialResampling(id.xy, surface, reservoir, rng, DiRuntimeParameters(), DiReservoirParameters(), DI_SHADE_ARRAY, beside, last_candidate);
  }
  float3 light = 0.f;
  if (RTXDI_IsValidDIReservoir(reservoir)) {
    const RAB_LightSample light_sample =
        RAB_SamplePolymorphicLight(RAB_LoadLightInfo(RTXDI_GetDIReservoirLightIndex(reservoir), false), surface, RTXDI_GetDIReservoirSampleUV(reservoir));
    float weight = RTXDI_GetDIReservoirInvPdf(reservoir);
    if (weight > 0.f && DiVisibleExact(surface.origin, light_sample.position)) {
      const DiLocalLight torch = DiLightOf(light_sample.light, false);
      weight *= TorchSmokeLeft(surface.origin, light_sample.position, uint4(id.xy, frame, DIM_SMOKE_TORCH));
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
