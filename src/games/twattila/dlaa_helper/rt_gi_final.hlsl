/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// ReSTIR GI's final shading in RTXDI's form (rt_gi_bridge.hlsli) [REF RTXPT Rtxpt\RTXDI\GIFinalShading.hlsl]: each bounce
// texel's reservoir through a visibility ray, RTX Remix's filter of the bright spots, its own path's sample back in by MIS,
// into the bounce (the light arriving, without the surface's albedo; the distance from the camera). This software contains
// source code provided by NVIDIA Corporation.
// Build (build.ps1): dxc -T cs_6_5 -I <RTXDI>\Include -Fh rt_gi_final.h -Vn RT_GI_FINAL; with -T cs_6_9 -D OPACITY_MICROMAPS
// -Vn RT_GI_FINAL_OMM. With -D NRD_SH (rt_gi_final_nrd.h, _OMM): for NRD's SH mode.
#define SMOKE_READ  // what the smoke on the chosen sample's way lets through (rt_path.hlsli SmokeLeft; flames: none)
#define SMOKE_FLAMES
#include "./rt_gi_bridge.hlsli"

#if defined(NRD_SH)
// out: where the light comes from, for REBLUR_FrontEnd_PackSh in the place of the path's own first direction (rt_path.hlsli
// nrd_direction): c1 is direction x luminance (NRD.hlsli _NRD_SG_Create), so two samples' add up to their sum's with the
// directions weighed by their luminances. With ReSTIR the direction is the chosen sample's [NV: NRD README.md:704 "get light
// direction in the current pixel from RESTIR"]; [OURS: where the final shading adds the own path's sample by MIS, its
// direction with it, by that same sum: NVIDIA shows no SH mode over a pair].
RWTexture2D<float4> nrd_direction : register(u119);
float NrdLuminance(float3 light) { return dot(light, float3(0.25f, 0.5f, 0.25f)); }  // NRD.hlsli _NRD_LinearToYCoCg's Y
#endif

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
  return GiLightShown(surface, reservoir.radiance, direction, sample_distance) * (reservoir.weightSum * saturate(dot(surface.normal, direction)) / RTXDI_PI);
}

// The bright spots' filter: a texel far over its 8 x 8 group's mean shows that mean, its reservoir stays as it is, so the light
// lives on in the history and in the neighbours [REF dxvk-remix src/dxvk/shaders/rtx/pass/rtxdi/
// restir_gi_final_shading.comp.slang:62-122 applyBoilingFilter, :336-345]. The limit, times the mean: from the low one at a
// grazing view to the high one face on; 10 to 20 [REF rtx_restir_gi_rayquery.h:131-132 boilingFilterMinThreshold,
// boilingFilterMaxThreshold], 15 to 20 for Ray Reconstruction [REF rtx_restir_gi_rayquery.cpp:252-255
// setToRayReconstructionPreset]. Remix's removal of a sample from the history goes by its specular light, which this bounce has
// none of.
static const float GI_FILTER_LOW = 10.f;
static const float GI_FILTER_LOW_RECONSTRUCTED = 15.f;
static const float GI_FILTER_HIGH = 20.f;

// The mean over a group's counted threads; every thread of the group must call it. [OURS: RTXDI's and Remix's form puts a wave's
// sums at thread / lanes, which needs waves of 32 lanes or more in thread order. Here they go to the slot of the wave's first lane,
// as rt_path.hlsli BoilTexel's twin, so that every legal wave size gives the same sums.]
static const uint GI_GROUP_THREADS = 64u;
groupshared float group_sums[GI_GROUP_THREADS];
groupshared uint group_counts[GI_GROUP_THREADS];
groupshared float group_mean;

float GroupMean(uint group_index, float value, bool counted) {
  const float wave_sum = WaveActiveSum(value);
  const uint wave_count = WaveActiveCountBits(counted);
  const bool first_lane = WaveIsFirstLane();
  group_sums[group_index] = first_lane ? wave_sum : 0.f;
  group_counts[group_index] = first_lane ? wave_count : 0u;
  GroupMemoryBarrierWithGroupSync();
  if (group_index == 0u) {
    float sum = 0.f;
    uint count = 0u;
    [loop]
    for (uint slot = 0u; slot < GI_GROUP_THREADS; ++slot) {
      sum += group_sums[slot];
      count += group_counts[slot];
    }
    group_mean = (count > 0u) ? sum / (float)count : 0.f;
  }
  GroupMemoryBarrierWithGroupSync();
  return group_mean;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID, uint group_index : SV_GroupIndex) {
  fade_pixel = id.xy;
  // Every thread reaches the group's barriers: off the bounce and in the sky with an empty reservoir.
  const uint2 texel = GiPixel(id.xy);
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(texel), false);
  RTXDI_GIReservoir reservoir = RTXDI_EmptyGIReservoir();
  if (RAB_IsSurfaceValid(surface)) reservoir = RTXDI_LoadGIReservoir(GiReservoirParameters(), id.xy, GI_ARRAY(GI_FINAL_INPUT));
#if defined(CONTROL_GI_FRESH)
  // Tests: a texel whose weight is over 10 / 0.7 - 9 times its group's mean shows its own path's sample, at most 15 times as heavy as
  // the one it replaces [OURS: ReSTIR PT's firefly replacement carried to ReSTIR GI; REF RTXDI-Library Include\Rtxdi\PT\
  // Decorrelation.hlsli:58-140, Source\ReSTIRPT.cpp:44-49. Its duplication map does not exist here: the cap always applies].
  if ((gi_roles & GI_FILTER_FRESH) != 0u) {
    float weight = 0.f;
    if (RTXDI_IsValidGIReservoir(reservoir)) weight = RAB_GetGISampleTargetPdfForSurface(reservoir.position, reservoir.radiance, surface) * reservoir.weightSum;
    if (weight > GroupMean(group_index, weight, weight > 0.f) * (10.f / 0.7f - 9.f)) {
      const float replaced_weight_sum = reservoir.weightSum;
      reservoir = GiInitialReservoir(texel);
      reservoir.weightSum = min(reservoir.weightSum, 15.f * replaced_weight_sum);
    }
  }
#endif
  const float3 to_sample = EyePlace(reservoir.position) - surface.position;
  const float sample_distance = length(to_sample);
  const float3 direction = to_sample / sample_distance;
  const float4 own_smoke = bounce[id.xy];  // the own ray's smoke (rt_path.hlsli PathTraceTexel): its light, and what it lets through
  float3 arriving = 0.f;
#if defined(NRD_SH)
  float3 coming = 0.f;
#endif
  if (RTXDI_IsValidGIReservoir(reservoir)) {
    arriving = GiArriving(surface, reservoir, direction, sample_distance);
    if ((gi_roles & GI_FINAL_VISIBILITY) != 0u && any(arriving > 0.f) && !GiSampleVisible(surface, direction, sample_distance)) arriving = 0.f;
    // The reservoirs hold the hit's light alone: what is see-through on this way takes its share here [NV: RTXDI FullSample
    // GI/FinalShading.hlsl:87-93, RAB_VisibilityTest.hlsli:79-142].
    if ((gi_roles & GI_FINAL_VISIBILITY) != 0u && any(arriving > 0.f)) {
      arriving *= SmokeLeft(surface.position, direction, GiSampleIsSky(sample_distance) ? SMOKE_SKY_WAY : sample_distance);
    }
  }
  // Before the own path's sample comes in, on the light with the surface's colour, only where the history is full and in groups
  // that lie whole in the bounce [REF restir_gi_final_shading.comp.slang:105, :341-342]. A blocked sample counts, with light 0.
  if ((gi_roles & GI_FILTER_SHOWN) != 0u) {
    const float shown = Luminance(arriving * surface.albedo);
    const float mean = GroupMean(group_index, shown, reservoir.weightSum > 0.f);
    // [OURS: the pixel's drawn normal, the bounce keeps no triangle's (Remix: geometryNormal, :264); so it can turn away from the
    // camera: saturate.]
    const float limit = lerp(((gi_roles & GI_FILTER_RECONSTRUCTED) != 0u) ? GI_FILTER_LOW_RECONSTRUCTED : GI_FILTER_LOW, GI_FILTER_HIGH,
                             saturate(dot(surface.normal, normalize(Camera() - surface.position))));
    if (reservoir.M >= gi_temporal.maxHistoryLength && all(GiPixel(id.xy | 7u) < uint2(bounce_width, bounce_height)) && shown > mean * limit) {
      arriving *= mean / shown;
    }
  }
  if (!RAB_IsSurfaceValid(surface)) return;  // the paths wrote its 0
  if (RTXDI_IsValidGIReservoir(reservoir)) {
#if defined(NRD_SH)
    coming = direction;
#endif
    if ((gi_roles & GI_FINAL_MIS) != 0u) {
      const RTXDI_GIReservoir initial = GiInitialReservoir(texel);
      const float3 to_initial = EyePlace(initial.position) - surface.position;
      const float initial_distance = length(to_initial);
      const float3 initial_direction = to_initial / initial_distance;
      // Each sample weighed by its own direction's rough lobe [REF RTXDI Samples\FullSample\Shaders\LightingPasses\GI\
      // FinalShading.hlsl:108-109]. RTXPT's GIFinalShading.hlsl weighs the initial one by the final one's: the two shares
      // no longer add up to 1 (a Lambert surface under an even sky 3.4 % too bright). The initial one behind its own ray's smoke
      // [REF the same file:44-55, throughput].
#if defined(NRD_SH)
      const float chosen_light = NrdLuminance(arriving) * (1.f - GiInitialShare(surface, direction));
      const float initial_light = NrdLuminance(own_smoke.w * GiArriving(surface, initial, initial_direction, initial_distance)) * GiInitialShare(surface, initial_direction);
      if (chosen_light + initial_light > 0.f) coming = (direction * chosen_light + initial_direction * initial_light) / (chosen_light + initial_light);
#endif
      arriving = arriving * (1.f - GiInitialShare(surface, direction))
                 + own_smoke.w * GiArriving(surface, initial, initial_direction, initial_distance) * GiInitialShare(surface, initial_direction);
    }
  }
  // The smoke's own light, whether a reservoir holds a sample or not [OURS OP-297: rt_path.hlsli PathTraceTexel].
  arriving += own_smoke.rgb;
  if (!all(isfinite(arriving))) arriving = 0.f;  // [REF RTXPT GIFinalShading.hlsl]
#if defined(NRD_SH)
  nrd_direction[id.xy] = float4(coming, 0.f);
#endif
  bounce[id.xy] = float4(arriving, distance(positions[min(texel * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)].xyz, Camera()));
}
