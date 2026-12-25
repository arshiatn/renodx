/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The ReSTIR PT module (the unified mode's, or the hybrid's Light Bounce alone, R-2801), its last pass: the light a pixel shows (R-1865 step P-0, b_u3d_1215 section 13): the
// sample the reuse kept, or, where NVIDIA's decorrelation says so, the pixel's own preserved one. RTXDI-Library 3.2 (NVIDIA
// RTX SDKs License; build\downloads) over our bridge, written from RTXDI FullSample's pass. This software contains source
// code provided by NVIDIA Corporation.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/FinalShading.hlsl:82-160.
// The bounce holds the light without the primary's base colour, w the surface's distance (what the Light Bounce's readers
// take: rt_path.hlsli's reuse). A shiny pixel's light is split: its matte part there, its shine into the reflections' texture. Then this frame's G-buffer becomes the last frame's (rt_pt_common.hlsli pt_previous_*).
#include "./rt_rtxdi_pt_bridge.hlsli"
#include "Rtxdi/PT/Decorrelation.hlsli"

// The light a shiny pixel shows as its two parts: `matte` still with the base colour in it, `shine` with its Fresnel. The split goes by
// what each lobe makes of that light (a sky's vertex: of its own sky); a mirror's own draw is all shine.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/FinalShading.hlsl:49-74, :56-61 (the direction of a path that
// joins later is drawn again from its own numbers).
void PtSplit(RAB_Surface surface, PtLobes lobes, RTXDI_PTReservoir reservoir, out float3 matte, out float3 shine, out float3 direction, out bool mirrored) {
  const float3 light = reservoir.weightSum * reservoir.targetFunction;
  direction = normalize(EyePlace(reservoir.translatedWorldPosition) - PT_LEAVING_PLACE(surface));
  mirrored = false;
  if (reservoir.rcVertexLength > 2u) {
    RTXDI_RandomSamplerState numbers = RTXDI_GetRngForShading(reservoir);
    RTXDI_BrdfRaySampleProperties drawn;
    PtDraw(surface, numbers, direction, drawn);
    mirrored = drawn.IsDelta();
  }
  if (mirrored) {
    matte = 0.f;
    shine = light;
  } else {
    PtShares shares = PtSharesOf(surface, lobes, direction);
    if (PtEndsInSky(reservoir)) {
      float3 matte_sky;
      float3 shine_sky;
      PtSkies(surface, direction, matte_sky, shine_sky);
      shares.matte *= matte_sky;
      shares.shine *= shine_sky;
    }
    const float3 both = shares.matte + shares.shine;
    matte = select(both > 0.f, light * shares.matte / both, 0.f);
    shine = select(both > 0.f, light * shares.shine / both, 0.f);
  }
  shine = select(and(isfinite(shine), shine >= 0.f), shine, 0.f);
}

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  if (any(pixel >= uint2(bounce_width, bounce_height))) return;
  const uint slot = g_Const.restirPT.bufferIndices.finalShadingInputBufferIndex;
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  if (!RAB_IsSurfaceValid(surface)) {
#if !defined(MUTANT_KEEP_INVALID)
    RTXDI_StorePTReservoir(RTXDI_EmptyPTReservoir(), g_Const.restirPT.reservoirBuffer, pixel, slot);
#endif
    bounce[pixel] = 0.f;
    return;
  }
  RTXDI_PTReservoir reservoir = RTXDI_LoadPTReservoir(g_Const.restirPT.reservoirBuffer, pixel, slot);
#if defined(PT_COLOUR)
  const float swap_odds =
#endif
  RTXDI_PTApplyDecorrelation(pixel, pixel, reservoir, g_Const.restirPT.decorrelation, g_Const.restirPT.bufferIndices,
                             g_Const.restirPT.reservoirBuffer, g_Const.runtime.frameIndex);
  // [OURS] 35: a pixel without a base colour shows no light, and its w 0 keeps it out of the Light Bounce apply's gather,
  // which would spread its 0 over its neighbours (the add-on's light_bounce_apply.hlsli), and out of NRD (rt_nrd_front.hlsl).
  const float3 colour = PtLobeColour(surface);
  float3 matte = reservoir.weightSum * reservoir.targetFunction;
  if (PtShines(surface)) {
    const PtLobes lobes = PtLobesOf(surface);
    float3 shine;
    float3 direction;
    bool mirrored;
    PtSplit(surface, lobes, reservoir, matte, shine, direction, mirrored);
    if ((g_Const.flags & PT_SHINE_WHOLE) == 0u) {
      // Game's Look: the game multiplies its own strength on, so the lobe's comes out, and the lobe's mean weight with it, as in the
      // hybrid's (rt_path.hlsli ReflectPixel).
      const float n_dot_v = saturate(lobes.view.z);
      const float3 strength = mirrored ? lobes.mirrored
                                       : MaterialShineBounces(lobes.alpha, n_dot_v, surface.specular_f0)
                                             * MaterialShineFresnel(surface.specular_f0, dot(surface.view_direction, normalize(surface.view_direction + direction)))
                                             * LobeMeanWeight(n_dot_v, lobes.alpha);
      shine = select(strength > 0.f, shine / strength, 0.f);
    }
    reflection[pixel] = StoredHalf(float4(reflection[pixel].rgb + shine, reflection[pixel].a));
  }
#if defined(PT_COLOUR)
  // The pick left the light of all the paths it weighed here (R-2562). Only where NVIDIA's decorrelation took the pixel's own new
  // path is that one shown instead: its dice, thrown again (spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/Decorrelation.hlsli:116-120).
  RTXDI_RandomSamplerState dice = RTXDI_InitRandomSampler(pixel, g_Const.runtime.frameIndex, RTXDI_PT_FINAL_SHADING_RANDOM_SEED);
  if (RTXDI_GetNextRandom(dice) < swap_odds)
#endif
  bounce[pixel] = any(colour > 0.f) ? float4(PtDemodulate(matte, colour), positions[pixel].w) : 0.f;
#if defined(MUTANT_SKY_TWICE)
  bounce[pixel] += float4(own_sky[((path_flags & PATH_SKY_PARITY) != 0u) ? 1u : 0u][pixel].rgb, 0.f);  // tests only
#endif

  const uint2 material = PtPackMaterial(RAB_GetMaterial(surface));
  pt_previous_normals[pixel] = OctahedralEncode(surface.normal);
  // By the normal as it was drawn, as RAB_GetGBufferSurface asks it, not the bent one of a surface that shines.
  const Neighbours neighbours = LoadNeighbours(int2(pixel));
  float3 drawn_normal = surface.normal;
  if (PtShines(surface)) drawn_normal = PT_KEPT_NORMAL(PixelNormalOf(pixel, positions[pixel], GuideNormal(pixel), neighbours));
  pt_previous_base_colour[pixel] = material.x | (PlanarOf(positions[pixel], drawn_normal, neighbours) ? PT_PLANAR : 0u);
  pt_previous_specular_rough[pixel] = material.y;
}
