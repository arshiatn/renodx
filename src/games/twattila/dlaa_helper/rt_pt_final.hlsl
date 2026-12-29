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
// The smoke on the first way of the path a pixel shows dims its light here, as RTXDI's ReSTIR GI does: the reservoirs hold none of it.
#define PT_FINAL_PASS
#if !defined(PT_COLOUR)  // tests only: its pixel shows the light of many paths at once, so there is no one way to ask
#define SMOKE_READ
#define SMOKE_FLAMES
#endif
#include "./rt_rtxdi_pt_bridge.hlsli"
#include "Rtxdi/PT/Decorrelation.hlsli"

RWTexture2D<float4> di_sky : register(u182);  // the sky's light arriving, from the direct light's memory (rt_di_shade.hlsl; PT_SKY_DIRECT)

// The first way of the path a pixel shows. One that joins later is drawn again from its own numbers.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/FinalShading.hlsl:54-61.
float3 PtShownWay(RAB_Surface surface, RTXDI_PTReservoir reservoir, out bool mirrored) {
  mirrored = false;
  if (reservoir.rcVertexLength <= 2u) return normalize(EyePlace(reservoir.translatedWorldPosition) - PT_LEAVING_PLACE(surface));
  RTXDI_RandomSamplerState numbers = RTXDI_GetRngForShading(reservoir);
  float3 direction;
  RTXDI_BrdfRaySampleProperties drawn;
  PtDraw(surface, numbers, direction, drawn);
  mirrored = drawn.IsDelta();
  return direction;
}

#if defined(SMOKE_READ)
// What the smoke on that way leaves of the path's light, this pixel's own: x for the matte part, which meets no flame, y for the shine.
// [REF: RTXDI's ReSTIR GI, carried over to PT: her PT's final pass asks no such ray.] Its length where the path joins later: the first ray
// walked again from the path's own numbers, as NVIDIA's ReSTIR PT gets it for the denoiser. The first way alone, as RTXDI's ReSTIR GI; RTX Remix
// asks behind a mirror too (geometry_resolver.slangh:3226).
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/GI/FinalShading.hlsl:84-93;
// Falcor@759aad0:Source/Modules/ReSTIRPathTracing/FetchDenoiserData.cs.slang:144-163, HybridShiftTraceRays.slang:131-168.
// A path whose way is wholly covered keeps its place and its count and gives no light here [NV: RTX Remix a437ee8 restir_gi_final_shading.comp.slang:361-370,
// `removeOccludedSamples` false; RTXDI-Library b67f61c PT/Reservoir.hlsli:230 counts every path]. RTXDI's ReSTIR GI sample alone leaves such a path
// out, uncounted (fdbd9b3 ShadeSecondarySurfaces.hlsl:71, :147): over a history the rest gets too bright.
float2 SmokeOnShownWay(RAB_Surface surface, RTXDI_PTReservoir reservoir, float3 direction, bool mirrored) {
  const float3 start = PT_LEAVING_PLACE(surface);
  const float flames = PtFlames(surface);
  const bool into_sky = PtEndsInSky(reservoir);
  const bool joined = reservoir.rcVertexLength <= 2u;  // the kept point is the first hit
  float range = SMOKE_SKY_WAY;
  if (joined && !into_sky) range = min(distance(EyePlace(reservoir.translatedWorldPosition), start), SMOKE_SKY_WAY);
  float2 left = 1.f;
  // [OURS OP-552: the walk for the length only where the endless way meets smoke. A shorter one never meets more, so the picture is the same;
  // Falcor walks without asking first.]
  [loop] for (uint walk = 0u; walk < 2u; ++walk) {
    left.x = mirrored ? 1.f : SmokeLeft(start, direction, range);
    left.y = (flames > 0.f) ? SmokeLeft(start, direction, range, flames) : left.x;
    if (joined || into_sky || walk != 0u || all(left == 1.f)) break;
    RayDesc ray;
    // Where RAB_PathTrace starts it: a way through a sheet from behind it, or it would end on the sheet.
    ray.Origin = RayStart((dot(direction, PtSideNormal(surface)) < 0.f) ? surface.behind : surface.origin, surface.face, direction);  // as RAB_PathTrace's
    ray.Direction = direction;
    ray.TMin = RayBegin(surface.face, PATH_RAY_TMIN);
    ray.TMax = max(PT_REACH, SMOKE_SKY_WAY);  // rt_rtxdi_pt_bridge.hlsli RAB_PathTrace: a mirror's end; the hit is the nearest one either way
    KnowSoldier(surface.face);
    start_card = surface.face.soldier - 1u;
    TRACE_SURFACE(query, ray)
    start_card = NO_CARD;
    if (query.CommittedStatus() == COMMITTED_NOTHING) break;
    range = min(query.CommittedRayT(), SMOKE_SKY_WAY);
  }
  return left;
}
#endif

// The light a shiny pixel shows as its two parts: `matte` still with the base colour in it, `shine` with its Fresnel. The split goes by
// what each lobe makes of that light (a sky's vertex: of its own sky); a mirror's own draw is all shine. `direction`, `mirrored`: PtShownWay's.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/FinalShading.hlsl:49-74.
void PtSplit(RAB_Surface surface, PtLobes lobes, RTXDI_PTReservoir reservoir, float3 direction, bool mirrored, out float3 matte, out float3 shine) {
  const float3 light = reservoir.weightSum * reservoir.targetFunction;
  if (mirrored) {
    matte = 0.f;
    shine = light;
  } else {
    PtShares shares = PtSharesOf(surface, lobes, direction);
    if (PtEndsInSky(reservoir)) {
      float3 matte_sky;
      float3 shine_sky;
      PtSkies(surface, direction, PT_FIRST_SKY ? PtSkyToward(surface, direction) : 0.f, matte_sky, shine_sky);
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
  fade_pixel = pixel;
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
  const bool shiny = PtShines(surface);
#if defined(SMOKE_READ)
  const bool smoky = (smoke_store & SMOKE_STORE_BOXES) != 0u && any(matte > 0.f);
#else
  const bool smoky = false;
#endif
  float3 direction = 0.f;
  bool mirrored = false;
  if (shiny || smoky) direction = PtShownWay(surface, reservoir, mirrored);
  float2 smoke = 1.f;
#if defined(SMOKE_READ)
  // Behind the decorrelation, which may have put the pixel's own new path in.
  [branch] if (smoky) smoke = SmokeOnShownWay(surface, reservoir, direction, mirrored);
#endif
  float sky_left = 1.f;  // of the memory's sky
  if (shiny) {
    const PtLobes lobes = PtLobesOf(surface);
#if defined(LOBE_SHARES)
    // That sky is a sum over all directions, so what the shine leaves of it is the mean over them
    // [NV: vk_gltf_renderer 2026.12 bsdf_ambient.h.slang:43-44]; cloth's share from behind keeps what the Fresnel at the view lets through
    // [NV: the same, :152-156] [OURS OP-651: its sample had one direction, which this pass no longer has, nor each side's own light].
    sky_left = MaterialMatteWhole(lobes.split);
#if MATTE_FORM == 0
    const float front_left = 1.f - MaterialShineAll(lobes.split.f0, lobes.split.f90, LobeShares(saturate(lobes.view.z), lobes.alpha));
    sky_left *= lerp(front_left, MaterialMatteBehind(lobes.split, saturate(lobes.view.z)), surface.transmittance);
#endif
#endif
    float3 shine;
    PtSplit(surface, lobes, reservoir, direction, mirrored, matte, shine);
    shine *= smoke.y;
#if !defined(PT_MATTE)
    if ((g_Const.flags & PT_SHINE_WHOLE) == 0u) {
      const float3 strength = PtShineStrength(surface, lobes, direction, mirrored);
      shine = select(strength > 0.f, shine / strength, 0.f);
    }
#endif
    reflection[pixel] = StoredHalf(float4(reflection[pixel].rgb + shine, reflection[pixel].a));
  }
  matte *= smoke.x;
#if defined(PT_COLOUR)
  // The pick left the light of all the paths it weighed here (R-2562). Only where NVIDIA's decorrelation took the pixel's own new
  // path is that one shown instead: its dice, thrown again (spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/Decorrelation.hlsli:116-120).
  RTXDI_RandomSamplerState dice = RTXDI_InitRandomSampler(pixel, g_Const.runtime.frameIndex, RTXDI_PT_FINAL_SHADING_RANDOM_SEED);
  if (RTXDI_GetNextRandom(dice) < swap_odds)
#else
  // The haze's and the smoke's own light on this frame's new paths (rt_pt_initial.hlsl), dimmed there by their own way's smoke. Without the
  // test last frame's bounce would come on top.
  if (PtWayLight()) matte += bounce[pixel].rgb;
#endif
  bounce[pixel] = any(colour > 0.f) ? float4(PtDemodulate(matte, colour), positions[pixel].w) : 0.f;
  // The memory's sky, past the dice above: it is no path's [NV: RTXDI FullSample UserInterface.cpp:359-360, its composite adds the two].
#if defined(LOBE_SHARES)
  if (di_sky[pixel].w > 0.f) sky_left = 1.f;  // its share by its own direction is in it (rt_di_shade.hlsl StoreSky)
#endif
  if ((g_Const.flags & PT_SKY_DIRECT) != 0u && any(colour > 0.f)) bounce[pixel] = StoredHalf(bounce[pixel] + float4(di_sky[pixel].rgb * sky_left, 0.f));
#if defined(MUTANT_SKY_TWICE)
  bounce[pixel] += float4(own_sky[((path_flags & PATH_SKY_PARITY) != 0u) ? 1u : 0u][pixel].rgb, 0.f);  // tests only
#endif

  const uint2 material = PtPackMaterial(RAB_GetMaterial(surface));
#if defined(MUTANT_STRAND_SHINE_KEPT)
  pt_previous_normals[pixel] = OctahedralEncode(surface.shine_normal);  // tests only
#else
  pt_previous_normals[pixel] = OctahedralEncode(surface.normal);
#endif
  // By the normal as it was drawn, as RAB_GetGBufferSurface asks it, not the bent one of a surface that shines.
  const Neighbours neighbours = LoadNeighbours(int2(pixel));
  float3 drawn_normal = surface.normal;
  uint strand = 0u;
  if (PtShines(surface)) {
    drawn_normal = PT_KEPT_NORMAL(PixelNormalOf(pixel, positions[pixel], GuideNormal(pixel), neighbours));
    strand = PtStrand(pixel) ? PT_STRAND : 0u;
  }
  pt_previous_base_colour[pixel] = material.x | (PlanarOf(positions[pixel], drawn_normal, neighbours) ? PT_PLANAR : 0u) | strand
                                   | ((surface.transmittance > 0.f) ? PT_SHEET : 0u);
  pt_previous_specular_rough[pixel] = material.y;
}
