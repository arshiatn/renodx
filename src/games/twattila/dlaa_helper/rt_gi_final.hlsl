/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// ReSTIR GI's final shading in RTXDI's form (rt_gi_bridge.hlsli) [REF RTXPT Rtxpt\RTXDI\GIFinalShading.hlsl]: each bounce
// texel's reservoir through a visibility ray, its own path's sample back in by MIS, into the bounce (the light arriving,
// without the surface's albedo; the distance from the camera). This software contains source code provided by NVIDIA
// Corporation.
// Build (build.ps1): dxc -T cs_6_5 -I <RTXDI>\Include -Fh rt_gi_final.h -Vn RT_GI_FINAL; with -T cs_6_9 -D OPACITY_MICROMAPS
// -Vn RT_GI_FINAL_OMM.
#include "./rt_gi_bridge.hlsli"

static const float GI_MAX_BRDF_VALUE = 1e4f;  // [REF RTXPT GIFinalShading.hlsl, kMaxBrdfValue]

// The initial sample's share of the light from one direction, the lobe's against a rougher one's [REF RTXPT GIFinalShading.hlsl
// GetMISWeight]. Lambert's lobe has no roughness: the rougher one (kMISRoughness) is the same, the share 1 / 8 wherever the lobe is
// over 1e-4.
float GiInitialShare(RAB_Surface surface, float3 direction) {
  const float3 lobe = GiLobe(surface, direction);
  const float3 rough_brdf = clamp(lobe, 1e-4f, GI_MAX_BRDF_VALUE);
  const float3 true_brdf = clamp(lobe, 0.f, GI_MAX_BRDF_VALUE);
  const float share = saturate(Luminance(true_brdf) / Luminance(true_brdf + rough_brdf));
  return share * share * share;
}

// A sample's light at a surface, without its albedo.
float3 GiArriving(RAB_Surface surface, RTXDI_GIReservoir reservoir, float3 direction, float sample_distance) {
  return GiLightAt(surface, reservoir.radiance, sample_distance) * (reservoir.weightSum * saturate(dot(surface.normal, direction)) / RTXDI_PI);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(id.xy), false);
  if (!RAB_IsSurfaceValid(surface)) return;  // off the bounce or the sky: the paths wrote its 0
  const RTXDI_GIReservoir reservoir = RTXDI_LoadGIReservoir(GiReservoirParameters(), id.xy, GI_ARRAY(GI_FINAL_INPUT));
  float3 arriving = 0.f;
  if (RTXDI_IsValidGIReservoir(reservoir)) {
    const float3 to_sample = reservoir.position - surface.position;
    const float sample_distance = length(to_sample);
    const float3 direction = to_sample / sample_distance;
    arriving = GiArriving(surface, reservoir, direction, sample_distance);
    if ((gi_roles & GI_FINAL_VISIBILITY) != 0u && any(arriving > 0.f) && !GiSampleVisible(surface, reservoir.position)) arriving = 0.f;
    if ((gi_roles & GI_FINAL_MIS) != 0u) {
      const RTXDI_GIReservoir initial = GiInitialReservoir(id.xy);
      const float3 to_initial = initial.position - surface.position;
      const float initial_distance = length(to_initial);
      const float3 initial_direction = to_initial / initial_distance;
      // Each sample weighed by its own direction's rough lobe [REF RTXDI Samples\FullSample\Shaders\LightingPasses\GI\
      // FinalShading.hlsl:108-109]. RTXPT's GIFinalShading.hlsl weighs the initial one by the final one's: the two shares
      // no longer add up to 1 (a Lambert surface under an even sky 3.4 % too bright).
      arriving = arriving * (1.f - GiInitialShare(surface, direction))
                 + GiArriving(surface, initial, initial_direction, initial_distance) * GiInitialShare(surface, initial_direction);
    }
  }
  if (!all(isfinite(arriving))) arriving = 0.f;  // [REF RTXPT GIFinalShading.hlsl]
  bounce[id.xy] = float4(arriving, distance(positions[min(id.xy * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)].xyz, Camera()));
}
