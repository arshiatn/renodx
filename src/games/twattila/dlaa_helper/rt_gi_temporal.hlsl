/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// ReSTIR GI's temporal pass in RTXDI's form (rt_gi_bridge.hlsli) [REF RTXPT Rtxpt\RTXDI\GITemporalResampling.hlsl]: each
// bounce texel's initial sample merged with last frame's reservoir where its surface was (five taps, then the texel's own
// place), its age limit drawn anew between a half and the whole. RTXDI's boiling filter works on the reflections'
// copy alone (on the bounce's own by a test switch): it empties a bright sample's reservoir; the bounce's shown light has RTX
// Remix's (rt_gi_final.hlsl). This software contains source code provided by NVIDIA Corporation.
// Build (build.ps1): dxc -T cs_6_5 -I <RTXDI>\Include -Fh rt_gi_temporal.h -Vn RT_GI_TEMPORAL (no ray: no micromap twin); -D GI_BIAS_RAYTRACED
// -Vn RT_GI_TEMPORAL_RAYTRACED, with -T cs_6_9 -D OPACITY_MICROMAPS -Vn RT_GI_TEMPORAL_RAYTRACED_OMM.
#include "./rt_gi_bridge.hlsli"
#include "Rtxdi/GI/TemporalResampling.hlsli"
#define RTXDI_ENABLE_BOILING_FILTER
#define RTXDI_BOILING_FILTER_GROUP_SIZE 8
#include "Rtxdi/GI/BoilingFilter.hlsli"

static const float GI_BOIL_REFLECTIONS = 0.35f;  // [REF RTXPT Rtxpt\RTXDI\RtxdiApplicationSettings.cpp:80-112]

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 local : SV_GroupThreadID) {
  // Every thread reaches the boiling filter's barriers: past the edge and in the sky with an empty reservoir.
  const uint2 texel = GiPixel(id.xy);
  const bool inside = texel.x < bounce_width && texel.y < bounce_height;
  RAB_Surface surface = RAB_EmptySurface();
  if (inside) {
    const uint2 pixel = min(texel * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
    const bool guides = (path_flags & PATH_GUIDES) != 0u;
    const uint2 packed = PackGiSurface(surface_normal[texel].xyz, guides ? guide_albedo[pixel].rgb : UNSEEN_ALBEDO, guides ? guide_roughness[pixel] : 1.f,
                                       guides ? Luminance(guide_specular_albedo[pixel].rgb) : 0.f);
    gi_surfaces[REUSE_SET][texel] = packed;
    surface = GiSurface(surface_origins[REUSE_SET][texel], packed, false);
  }
  RTXDI_GIReservoir reservoir = RTXDI_EmptyGIReservoir();
  if (RAB_IsSurfaceValid(surface)) {
    reservoir = GiInitialReservoir(texel);
    if ((path_flags & PATH_REUSE_HISTORY) != 0u) {
#if defined(GI_BIAS_RAYTRACED)
      surface.moved = SurfaceMoved(texel, surface);
#endif
      RTXDI_RandomSamplerState rng = GiSampler(texel, DIM_GI_TEMPORAL);
      RTXDI_GITemporalResamplingParameters parameters = gi_temporal;
      parameters.maxReservoirAge *= (0.5f + RTXDI_GetNextRandom(rng) * 0.5f);
      reservoir = RTXDI_GITemporalResampling(texel, surface, GiMotion(texel, surface), GI_ARRAY(GI_TEMPORAL_INPUT), reservoir, rng, GiRuntimeParameters(),
                                             GiReservoirParameters(), parameters);
    }
  }
  // Waves under 32 lanes skip it, as rt_path.hlsli BoilTexel [OURS: RTXDI's header has no form there
  // (Utils\BoilingFilter.hlsli:18-21, :42)].
  RTXDI_GIReservoir filtered = reservoir;
  if (WaveGetLaneCount() >= RTXDI_BOILING_FILTER_MIN_LANE_COUNT) {
    RTXDI_GIBoilingFilter(local.xy, (gi_boil_strength > 0.f) ? gi_boil_strength : GI_BOIL_REFLECTIONS, filtered);
  }
  if (gi_boil_strength > 0.f) reservoir = filtered;
  if (!inside) return;
  StoreGiReservoir(reservoir, id.xy, GI_TEMPORAL_OUTPUT);
  // Reflection Reuse "From ReSTIR GI" (rt_path.hlsli ReflectPixel) divides ContactShade out of the surfaces' samples, the
  // other builds' paths having it in their light; the sky's are none (their hit's normal 0). Nothing after it holds a bright
  // sample back there [RTX Remix takes those out of its reservoirs too: restir_gi_final_shading.comp.slang:107-111], so its copy is
  // the filtered one.
  Reservoir shown = (Reservoir)0;
  const float sample_distance = distance(EyePlace(filtered.position), surface.position);
  if (filtered.weightSum > 0.f && !GiSampleIsSky(sample_distance)) {
    shown.hit = filtered.position;
    shown.hit_normal = filtered.normal;
    shown.light = GiLightAt(surface, filtered.radiance, sample_distance) * ContactShade(sample_distance);
    shown.weight = filtered.weightSum;
    shown.count = (float)filtered.M;
  }
  StoreReservoir(reuse_samples[REUSE_SET], reuse_data[REUSE_SET], texel, shown, surface.normal);
  // The pair's other pixel has none this frame: the reflections there keep their own rays alone.
  if (bounce_field != 0u && (texel.x ^ 1u) < bounce_width) {
    StoreReservoir(reuse_samples[REUSE_SET], reuse_data[REUSE_SET], uint2(texel.x ^ 1u, texel.y), (Reservoir)0, 0.f);
  }
}
