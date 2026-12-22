/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// ReSTIR GI's final shading in RTXDI's form (rt_gi_bridge.hlsli) [REF RTXPT Rtxpt\RTXDI\GIFinalShading.hlsl]: each bounce
// texel's reservoir through a visibility ray, its own path's sample back in by MIS, into the bounce (the light arriving,
// without the surface's albedo; the distance from the camera). This software contains source code provided by NVIDIA
// Corporation.
// Build (build.ps1): dxc -T cs_6_5 -I <RTXDI>\Include -Fh rt_gi_final.h -Vn RT_GI_FINAL; with -T cs_6_9 -D OPACITY_MICROMAPS
// -Vn RT_GI_FINAL_OMM. With -D NRD_SH (rt_gi_final_nrd.h, _OMM): for NRD's SH mode.
#include "./rt_gi_bridge.hlsli"

#if defined(NRD_SH)
// out: where the light comes from, for REBLUR_FrontEnd_PackSh in the place of the path's own first direction (rt_path.hlsli
// nrd_direction): c1 is direction x luminance (NRD.hlsli _NRD_SG_Create), so two samples' add up to their sum's with the
// directions weighed by their luminances. With ReSTIR the direction is the chosen sample's [NV: NRD README.md:702 "get light
// direction in the current pixel from RESTIR"]; [OURS: where the final shading adds the own path's sample by MIS, its
// direction with it, by that same sum: NVIDIA shows no SH mode over a pair].
RWTexture2D<float4> nrd_direction : register(u119);
float NrdLuminance(float3 light) { return dot(light, float3(0.25f, 0.5f, 0.25f)); }  // NRD.hlsli _NRD_LinearToYCoCg's Y
#endif

static const float GI_MIS_ROUGHNESS = 0.2f;     // [REF RTXPT GIFinalShading.hlsl kMISRoughness]
static const float GI_MAX_BRDF_VALUE = 1e4f;    // [REF there, kMaxBrdfValue]

// Whether the light of a reservoir's sample reaches a surface.
bool GiSampleVisible(RAB_Surface surface, RTXDI_GIReservoir reservoir) {
  const float3 to_sample = reservoir.position - surface.position;
  const float sample_distance = length(to_sample);
  if (GiSampleIsSky(sample_distance)) {
    // As the path that found it: past every surface within reach, no grass beside its start.
    const float3 direction = to_sample / sample_distance;
    return !SURFACE_OCCLUDED(surface.position, direction, FirstRange()) && FirstSkyOpen(surface.position, direction, FirstRange());
  }
  // The ray ends where a ray would leave the sample's surface [OURS: RTXPT stops rayEpsilon, 1e-4 m, short
  // (RtxdiPass.h:77, RtxdiApplicationBridge.hlsli:572-591): under one step of a coordinate past 1024 m, where the ray met
  // the sample's own triangle. The end is RTXPT's own start function there, PathTracerHelpers.hlsli:34-38].
  const float3 extent = abs(reservoir.position);
  const float3 to_end = LeavingOrigin(reservoir.position, reservoir.normal, max(extent.x, max(extent.y, extent.z))) - surface.position;
  const float end_distance = length(to_end);
  return !SURFACE_OCCLUDED(surface.position, to_end / end_distance, end_distance);
}

// The initial sample's share of the light from one direction, the lobe's against a rougher one's [REF GetMISWeight].
float GiInitialShare(RAB_Surface surface, float3 direction) {
  RAB_Surface roughened = surface;
  roughened.roughness = max(surface.roughness, GI_MIS_ROUGHNESS);
  const float3 rough_brdf = clamp(GiLobe(roughened, direction), 1e-4f, GI_MAX_BRDF_VALUE);
  const float3 true_brdf = clamp(GiLobe(surface, direction), 0.f, GI_MAX_BRDF_VALUE);
  const float share = saturate(Luminance(true_brdf) / Luminance(true_brdf + rough_brdf));
  return share * share * share;
}

// A sample's light at a surface, without its albedo.
float3 GiArriving(RAB_Surface surface, RTXDI_GIReservoir reservoir, float3 direction, float sample_distance) {
  return reservoir.radiance * (reservoir.weightSum * GiShare(sample_distance) * saturate(dot(surface.normal, direction)) / RTXDI_PI);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(id.xy), false);
  if (!RAB_IsSurfaceValid(surface)) return;  // off the bounce or the sky: the paths wrote its 0
  const RTXDI_GIReservoir reservoir = RTXDI_LoadGIReservoir(GiReservoirParameters(), id.xy, GI_ARRAY(GI_FINAL_INPUT));
  float3 arriving = 0.f;
#if defined(NRD_SH)
  float3 coming = 0.f;
#endif
  if (RTXDI_IsValidGIReservoir(reservoir)) {
    const float3 to_sample = reservoir.position - surface.position;
    const float sample_distance = length(to_sample);
    const float3 direction = to_sample / sample_distance;
    arriving = GiArriving(surface, reservoir, direction, sample_distance);
    if ((gi_roles & GI_FINAL_VISIBILITY) != 0u && any(arriving > 0.f) && !GiSampleVisible(surface, reservoir)) arriving = 0.f;
#if defined(NRD_SH)
    coming = direction;
#endif
    if ((gi_roles & GI_FINAL_MIS) != 0u) {
      const RTXDI_GIReservoir initial = GiInitialReservoir(id.xy);
      const float3 to_initial = initial.position - surface.position;
      const float initial_distance = length(to_initial);
      const float3 initial_direction = to_initial / initial_distance;
      // Each sample weighed by its own direction's rough lobe [REF RTXDI Samples\FullSample\Shaders\LightingPasses\GI\
      // FinalShading.hlsl:108-109]. RTXPT's GIFinalShading.hlsl weighs the initial one by the final one's: the two shares
      // no longer add up to 1 (a Lambert surface under an even sky 3.4 % too bright).
#if defined(NRD_SH)
      const float chosen_light = NrdLuminance(arriving) * (1.f - GiInitialShare(surface, direction));
      const float initial_light = NrdLuminance(GiArriving(surface, initial, initial_direction, initial_distance)) * GiInitialShare(surface, initial_direction);
      if (chosen_light + initial_light > 0.f) coming = (direction * chosen_light + initial_direction * initial_light) / (chosen_light + initial_light);
#endif
      arriving = arriving * (1.f - GiInitialShare(surface, direction))
                 + GiArriving(surface, initial, initial_direction, initial_distance) * GiInitialShare(surface, initial_direction);
    }
  }
  if (!all(isfinite(arriving))) arriving = 0.f;  // [REF RTXPT GIFinalShading.hlsl]
#if defined(NRD_SH)
  nrd_direction[id.xy] = float4(coming, 0.f);
#endif
  bounce[id.xy] = float4(arriving, distance(positions[min(id.xy * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)].xyz, Camera()));
}
