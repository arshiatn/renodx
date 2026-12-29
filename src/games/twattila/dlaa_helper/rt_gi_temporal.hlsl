/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// ReSTIR GI's temporal pass in RTXDI's form (rt_gi_bridge.hlsli) [REF RTXPT Rtxpt\RTXDI\GITemporalResampling.hlsl]: each
// bounce texel's initial sample merged with last frame's reservoir where its surface was (five taps, then the texel's own
// place), its age limit drawn anew between a half and the whole. RTXDI's boiling filter works on the reflections'
// copy alone, on the bounce's own with NRD Exact Light (RTXDI's strength, .2: rt_d3d12.hpp) or by a test switch: it empties a bright sample's
// reservoir; else the bounce's shown light has RTX Remix's (rt_gi_final.hlsl). This software contains source code provided by NVIDIA Corporation.
// Build (build.ps1): dxc -T cs_6_5 -I <RTXDI>\Include -Fh rt_gi_temporal.h -Vn RT_GI_TEMPORAL (no ray: no micromap twin); -D GI_BIAS_RAYTRACED
// -Vn RT_GI_TEMPORAL_RAYTRACED, with -T cs_6_9 -D OPACITY_MICROMAPS -Vn RT_GI_TEMPORAL_RAYTRACED_OMM; -D GI_EXACT_WEIGHTS beside it
// -Vn RT_GI_TEMPORAL_EXACT, _EXACT_OMM.
#include "./rt_gi_bridge.hlsli"
#define RTXDI_LoadGIReservoir     GiLoadReservoir
#define RTXDI_CombineGIReservoirs GiCombineReservoirs
#define RAB_GetTemporalConservativeVisibility(surface, previous, place) GiVisibleTemporal(surface, previous, place, curReservoir.normal)
#include "Rtxdi/GI/TemporalResampling.hlsli"
#undef RTXDI_LoadGIReservoir
#undef RTXDI_CombineGIReservoirs
#undef RAB_GetTemporalConservativeVisibility
#include "./rt_pt_boiling.hlsli"
#include "Rtxdi/GI/BoilingFilter.hlsli"

static const float GI_BOIL_REFLECTIONS = 0.35f;  // [REF RTXPT Rtxpt\RTXDI\RtxdiApplicationSettings.cpp:80-112]

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 local : SV_GroupThreadID) {
  fade_pixel = id.xy;
  gi_own_fade = gi_fade = GiFadeBits(FadeNumber());  // the paths' dispatch has the same index
  // Every thread reaches the boiling filter's barriers: past the edge and in the sky with an empty reservoir.
  const uint2 texel = GiPixel(id.xy);
  const bool inside = texel.x < bounce_width && texel.y < bounce_height;
  RAB_Surface surface = RAB_EmptySurface();
  if (inside) {
    const uint2 pixel = GiShownPixel(texel);
    const bool guides = (path_flags & PATH_GUIDES) != 0u;
    const uint2 packed = PackGiSurface(surface_normal[texel].xyz, guides ? guide_albedo[pixel].rgb : UNSEEN_ALBEDO, guides ? guide_roughness[pixel] : 1.f,
                                       guides ? Luminance(guide_specular_albedo[pixel].rgb) : 0.f);
    gi_surfaces[REUSE_SET][texel] = packed;
    const float4 start = surface_origins[REUSE_SET][texel];
    surface = GiWithBack(GiSurface(start, packed, DrawnFaceAt(int2(pixel), start), false), texel, start, false);
  }
  RTXDI_GIReservoir reservoir = RTXDI_EmptyGIReservoir();
  if (RAB_IsSurfaceValid(surface)) {
    reservoir = GiInitialReservoir(texel);
    if ((path_flags & PATH_REUSE_HISTORY) != 0u) {
#if defined(GI_BIAS_RAYTRACED)
      surface.moved = SurfaceMoved(texel, surface);
      gi_today = surface;
#endif
      RTXDI_RandomSamplerState rng = GiSampler(texel, DIM_GI_TEMPORAL);
      RTXDI_GITemporalResamplingParameters parameters = gi_temporal;
      parameters.maxReservoirAge *= (0.5f + RTXDI_GetNextRandom(rng) * 0.5f);
      gi_own_next = RTXDI_IsValidGIReservoir(reservoir);
      reservoir = RTXDI_GITemporalResampling(texel, surface, GiMotion(texel, surface), GI_ARRAY(GI_TEMPORAL_INPUT), reservoir, rng, GiRuntimeParameters(),
                                             GiReservoirParameters(), parameters);
    }
  }
  const bool copied = (gi_roles & GI_COPY) != 0u;
  RTXDI_GIReservoir filtered = reservoir;
  if (copied || gi_boil_strength > 0.f) {  // the same for every thread
    RTXDI_GIBoilingFilter(local.xy, (gi_boil_strength > 0.f) ? gi_boil_strength : GI_BOIL_REFLECTIONS, filtered);
  }
  if (gi_boil_strength > 0.f) reservoir = filtered;
  if (!inside) return;
  StoreGiReservoir(reservoir, id.xy, GI_TEMPORAL_OUTPUT);
  if (!copied) return;
  // Reflection Reuse "From ReSTIR GI" (rt_path.hlsli ReflectPixel) reads the surfaces' samples here; the sky's are none (their
  // hit's normal 0). Nothing after it holds a bright sample back there [RTX Remix takes those out of its reservoirs too: restir_gi_final_shading.comp.slang:107-111], so its copy is
  // the filtered one, as NVIDIA's one reservoir lights the reflections too [NV: RTXDI FullSample GI\TemporalResampling.hlsl:58-65,
  // GI\FinalShading.hlsl:78, :122; RTXPT GITemporalResampling.hlsl:101-112, GIFinalShading.hlsl:35]. The haze and the smoke of its way are in
  // its light, and the reflections lay them on no second time (PATH_REUSE_HAZE, PATH_REUSE_SMOKE).
  Reservoir shown = (Reservoir)0;
  const float sample_distance = length(GiToSample(surface, filtered.position));
  if (filtered.weightSum > 0.f && !GiSampleIsSky(sample_distance)) {
    shown.hit = filtered.position;
    shown.hit_normal = filtered.normal;
    shown.light = GiLightAt(surface, filtered.radiance, sample_distance);
    shown.weight = filtered.weightSum;
    shown.count = (float)filtered.M;
  }
  StoreReservoir(reuse_samples[COPY_SET], reuse_data[COPY_SET], texel, shown, surface.normal);
}
