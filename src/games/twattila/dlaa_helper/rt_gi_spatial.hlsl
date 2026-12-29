/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// ReSTIR GI's spatial pass in RTXDI's form (rt_gi_bridge.hlsli) [REF RTXPT Rtxpt\RTXDI\GISpatialResampling.hlsl]: each
// bounce texel's temporal reservoir merged with two neighbours' within 32 render pixels; its result is the next frame's
// history. This software contains source code provided by NVIDIA Corporation.
// Build (build.ps1): dxc -T cs_6_5 -I <RTXDI>\Include -Fh rt_gi_spatial.h -Vn RT_GI_SPATIAL (no ray: no micromap twin); -D GI_BIAS_RAYTRACED
// -Vn RT_GI_SPATIAL_RAYTRACED, with -T cs_6_9 -D OPACITY_MICROMAPS -Vn RT_GI_SPATIAL_RAYTRACED_OMM; -D GI_EXACT_WEIGHTS beside it
// -Vn RT_GI_SPATIAL_EXACT, _EXACT_OMM.
#include "./rt_gi_bridge.hlsli"
#define RTXDI_LoadGIReservoir     GiLoadReservoir
#define RTXDI_CombineGIReservoirs GiCombineReservoirs
#define RAB_GetConservativeVisibility(surface, place) GiVisible(surface, place, curReservoir.normal)
#include "Rtxdi/GI/SpatialResampling.hlsli"
#undef RTXDI_LoadGIReservoir
#undef RTXDI_CombineGIReservoirs
#undef RAB_GetConservativeVisibility

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
  const uint2 texel = GiPixel(id.xy);
  if (texel.x >= bounce_width || texel.y >= bounce_height) return;
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(texel), false);
  RTXDI_GIReservoir reservoir = RTXDI_EmptyGIReservoir();
#if defined(GI_EXACT_WEIGHTS)
  gi_today = surface;
#endif
  if (RAB_IsSurfaceValid(surface)) {
    reservoir = RTXDI_LoadGIReservoir(GiReservoirParameters(), id.xy, GI_ARRAY(GI_SPATIAL_INPUT), gi_own_fade);
    gi_fade = gi_own_fade;
    gi_own_next = RTXDI_IsValidGIReservoir(reservoir);
    RTXDI_RandomSamplerState rng = GiSampler(texel, DIM_GI_SPATIAL);
    reservoir = RTXDI_GISpatialResampling(texel, surface, GI_ARRAY(GI_SPATIAL_INPUT), reservoir, rng, GiRuntimeParameters(), GiReservoirParameters(),
                                          gi_spatial);
  }
  StoreGiReservoir(reservoir, id.xy, GI_SPATIAL_OUTPUT);
}
