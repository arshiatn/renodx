/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// RTXDI-Library 3.2's path reservoir whose reconnection point is a triangle of its body (R-2735; rt_body_place.hlsli). The library's
// file is included as it is (NVIDIA RTX SDKs License; build\downloads; not part of this file): its type takes three members more
// where it names maxM, and the functions that have to know the body come under other names; below stand their forms with it, each
// over the library's own. The 64 bytes stay.
// This software contains source code provided by NVIDIA Corporation.
// Falcor's reservoir (the ReSTIR PT paper's code) keeps the hit and the light ARRIVING at it with its direction:
// Source\Modules\ReSTIRPathTracing\PathReservoir.slang:254-297, :309-338, :580; its place, normal and lobe are taken anew by every
// reader (Shift.slang:288, :307-385). The changed area of its triangle: Reservoir Splatting 2025 (the Jacobian's area ratio).
//   word        a place in the world (the library's)   a triangle of a body
//   Data2.w     bits 5, 6: 0                           bit 5; bit 6: the normal is turned against the corners' order
//   Data0.xyz   the place                              the body's number, the triangle in its mesh, the barycentrics
//   Data1.x     the normal                             the arriving light's direction, octahedral
//   Data1.z     distance^2 / cosine                    the same / the triangle's area
// -D PT_BODY_POINTS=3 (Falcor's option for moving scenes): a triangle's words hold the light the path ends at too, so that it can be
// traced anew:
//   Data0.y     top 4 bits: which of its surface's light points the path's light has (PtLightPoint). The triangle is counted in
//               its own mesh: under 2^25 (rt_d3d12.hpp asserts that 28 bits hold it)
//   Data1.y     low half: the light's number in its frame's list, PT_SUN_LIGHT, PT_PICKED_SKY, PT_SKY_LIGHT (high half: M)
//   Data1.w     the odds: what sampling divided the light by (PathReservoir.slang:317 lightPdf). Falcor draws its light again from a
//               stored seed, and leaves that out where its light tiles gave it (HybridShiftTraceRays.slang:318-319, :339); our
//               picks come from ReGIR's cells, gone by the next frame: the odds are carried with the path and the light is read anew,
//               as RTXDI's lights keep theirs over frames [NV: RTXDI-Library DI\Reservoir.hlsli:28-30, DI\TemporalResampling.hlsli:177-184].
//               The light's point is not carried but drawn again from the stored seed (PtLightPoint).
//   Data2.xyz   what arrives at the point (:327 reconnectionIncidentRadiance), without the point's own share of that direction
//   Data2.w     bits 8 to 11 rcVertexLength, 12 to 15 pathLength, 16 to 23 the triangle's geometry
// And with the hits' materials (PT_POINT_VALUES), which a matte point's words do not tell:
//   Data0.y     the top bit PT_BODY_AFTER_MATTE; the light point's three: the try, 6 the sun's, 7 the sky's. The rest stands where a build
//               without materials reads it (rt_pt_final.hlsl)
//   Data1.w     the sign PT_BODY_SHINE_DRAWN: the odds are never under 0
//   Data2.xyz   what arrives, without PtPointValue: that is made again by every move (rt_pt_point_material.hlsli). Until then the odds of
//               the way back from the point (rcWiPdf) are 0: the library's test of them passes, and the move's own stands in its place
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_RESERVOIR_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_RESERVOIR_HLSLI_

#if defined(RTXDI_PT_RESERVOIR_HLSLI)
#error "RTXDI's PT\Reservoir.hlsli comes in through rt_pt_reservoir.hlsli"
#endif

// body: {number, triangle, barycentrics, PT_BODY_*}; 0: a place in the world. arriving: the light's direction at the point, as
// stored: never decoded and encoded again. body_area: the triangle's in the world, today's.
#define maxM \
  maxM = 0xffff; uint4 body; uint arriving; float body_area; PT_LIGHT_MEMBERS static const uint maxM_again
#if PT_BODY_POINTS == 3
// light, odds, draw: the words above. kept: last frame's path (the temporal pass; never stored).
#if defined(PT_POINT_VALUES)
#define PT_LIGHT_MEMBERS uint light; float odds; uint draw; bool kept; float3 arrives;
#else
#define PT_LIGHT_MEMBERS uint light; float odds; uint draw; bool kept;
#endif
#else
#define PT_LIGHT_MEMBERS
#endif
#define RTXDI_InternalSimplePTResample PtLibraryResample
#define RTXDI_CombinePTReservoirs      PtLibraryCombine
#define RTXDI_MakePTReservoir          PtLibraryMakeReservoir
#define RTXDI_PackPTReservoir          PtLibraryPackReservoir
#define RTXDI_UnpackPTReservoir        PtLibraryUnpackReservoir
#define RTXDI_StorePTReservoir         PtLibraryStoreReservoir
#define RTXDI_LoadPTReservoir          PtLibraryLoadReservoir
#include "Rtxdi/PT/Reservoir.hlsli"
#undef maxM
#undef RTXDI_InternalSimplePTResample
#undef RTXDI_CombinePTReservoirs
#undef RTXDI_MakePTReservoir
#undef RTXDI_PackPTReservoir
#undef RTXDI_UnpackPTReservoir
#undef RTXDI_StorePTReservoir
#undef RTXDI_LoadPTReservoir

#if defined(PT_LAST_SCENE_BUILD)
static bool pt_chosen_kept = false;  // the resampling holds last frame's path
#endif

bool RTXDI_InternalSimplePTResample(inout RTXDI_PTReservoir reservoir, const RTXDI_PTReservoir added, float random, float3 target, float normalization, float samples) {
  const bool taken = PtLibraryResample(reservoir, added, random, target, normalization, samples);
  if (taken) {
    reservoir.body = added.body;
    reservoir.arriving = added.arriving;
    reservoir.body_area = added.body_area;
    pt_chosen_body = added.body.w;
#if PT_BODY_POINTS == 3
    reservoir.light = added.light;
    reservoir.odds = added.odds;
    reservoir.draw = added.draw;
#endif
#if defined(PT_POINT_VALUES)
    reservoir.arrives = added.arrives;
#endif
#if defined(PT_LAST_SCENE_BUILD)
    pt_chosen_kept = added.kept;
#endif
  }
  return taken;
}
bool RTXDI_CombinePTReservoirs(inout RTXDI_PTReservoir reservoir, RTXDI_PTReservoir added, float random, float3 target) {
  return RTXDI_InternalSimplePTResample(reservoir, added, random, target, added.weightSum * added.M, added.M);
}

// Where the point ends the path (rcVertexLength == pathLength) it is the sky or a numbered light, never a body.
RTXDI_PTReservoir RTXDI_MakePTReservoir(const float3 target, const uint seed, const uint index, const uint rc_vertex_length, const uint path_length,
                                        const float partial_jacobian, const float rc_wi_pdf, const float3 position, const float3 normal, const float3 radiance,
                                        const float pdf) {
  RTXDI_PTReservoir reservoir = PtLibraryMakeReservoir(target, seed, index, rc_vertex_length, path_length, partial_jacobian, rc_wi_pdf, position, normal, radiance, pdf);
#if defined(MUTANT_BODY_OF_THE_SKY)
  if (rc_vertex_length <= path_length && pt_named_body.w != 0u) {  // tests only: the sky's point keeps the number of the surface its ray left
#elif defined(PT_POINT_VALUES) && !defined(MUTANT_WATER_BODY_KEPT)  // tests only: a point with water behind it keeps its body
  if (rc_vertex_length < path_length && pt_named_body.w != 0u && !pt_named_crossed) {
#else
  if (rc_vertex_length < path_length && pt_named_body.w != 0u) {
#endif
    float3 place;
    float3 face;
    uint record;
#if PT_BODY_POINTS == 3
    float error_scale;
    if (BodyPlace(pt_named_body.xyz, pt_named_body.w >> 8, (pt_named_body.w & PT_BODY_BACK) != 0u, place, face, reservoir.body_area, record, error_scale)) {
#else
    if (BodyPlace(pt_named_body.xyz, (pt_named_body.w & PT_BODY_BACK) != 0u, place, face, reservoir.body_area, record)) {
#endif
      reservoir.body = pt_named_body;
      reservoir.arriving = pt_named_arriving;
#if defined(PT_POINT_VALUES)
      if (pt_named_shine_drawn) reservoir.body.w |= PT_BODY_SHINE_DRAWN;
      reservoir.arrives = select(pt_named_value > 0.f, reservoir.radiance / pt_named_value, 0.f);
#else
      reservoir.rcWiPdf = pt_named_share;
#endif
#if PT_BODY_POINTS == 3
      reservoir.light = pt_named_light;
      reservoir.odds = pt_named_odds;
      reservoir.draw = pt_named_draw;
#endif
    }
  }
  return reservoir;
}

RTXDI_PackedPTReservoir RTXDI_PackPTReservoir(RTXDI_PTReservoir reservoir) {
  RTXDI_PackedPTReservoir packed = PtLibraryPackReservoir(reservoir);
  if (reservoir.body.w != 0u) {
    packed.Data0.xyz = reservoir.body.xyz;
    packed.Data1.x = reservoir.arriving;
    packed.Data1.y &= 0xFFFF0000u;
    packed.Data1.z = asuint(reservoir.partialJacobian / reservoir.body_area);
#if PT_BODY_POINTS == 3
#if defined(MUTANT_POINT_DRAW_LOST)
    packed.Data0.y |= 13u << 28;  // tests only: a point no light was picked with
#elif defined(PT_POINT_VALUES)
    packed.Data0.y |= ((reservoir.draw & 7u) << 28) | (((reservoir.body.w & PT_BODY_AFTER_MATTE) != 0u) ? 0x80000000u : 0u);
#else
    packed.Data0.y |= reservoir.draw << 28;
#endif
    packed.Data1.y |= reservoir.light;
    packed.Data1.w = asuint(reservoir.odds);
#if defined(PT_POINT_VALUES)
    if ((reservoir.body.w & PT_BODY_SHINE_DRAWN) != 0u) packed.Data1.w |= 0x80000000u;
    packed.Data2.xyz = asuint(reservoir.arrives);
#else
    packed.Data2.xyz = asuint((reservoir.rcWiPdf > 0.f) ? reservoir.radiance / reservoir.rcWiPdf : 0.f);
#endif
    packed.Data2.w = (packed.Data2.w & 0xFF0000FFu) | (reservoir.rcVertexLength << 8) | (reservoir.pathLength << 12) | ((reservoir.body.w & 0xFF00u) << 8);
#endif
    packed.Data2.w |= (reservoir.body.w & (PT_BODY_MOVES | PT_BODY_BACK)) << 5;
  }
  return packed;
}

// A point whose body is gone: no light and no way there, but its pixel's paths still count (Falcor adds M whatever the move
// gave: PathReservoir.slang:456-459).
void PtLoseBody(inout RTXDI_PTReservoir reservoir) {
  reservoir.translatedWorldPosition = 0.f;
  reservoir.worldNormal = float3(0.f, 1.f, 0.f);
  reservoir.weightSum = 0.f;
  reservoir.radiance = 0.f;
#if defined(PT_POINT_VALUES)
  reservoir.arrives = 0.f;
#endif
  reservoir.rcVertexLength = 0u;
  reservoir.pathLength = 0u;
  reservoir.body = 0u;
#if defined(MUTANT_BODY_GONE_M_0)
  reservoir.M = 0.f;  // tests only
#endif
}

#if PT_BODY_POINTS == 3
// A path's surface at a hit, as RAB_PathTrace makes it (rt_rtxdi_pt_bridge.hlsli); its base colour is the caller's.
RAB_Surface PtHitSurface(float3 position, float3 normal, float error_scale, float transmittance) {
  RAB_Surface surface = RAB_EmptySurface();
  surface.position = position;
  surface.origin = LeavingOrigin(position, normal, error_scale);
  surface.behind = LeavingOrigin(position, -normal, error_scale);
  surface.normal = normal;
  surface.face_normal = normal;
  surface.transmittance = transmittance;
  return surface;
}

// The path's point as its triangle is now, or while pt_asks_last as it was: its place and normal, the area, the surface and its share
// of the arriving light's direction. False: no triangle there.
bool PtTakePoint(inout RTXDI_PTReservoir reservoir, out RAB_Surface surface) {
  float3 normal;
  uint record;
  float error_scale;
  surface = RAB_EmptySurface();
  if (!BodyPlace(reservoir.body.xyz, reservoir.body.w >> 8, (reservoir.body.w & PT_BODY_BACK) != 0u, reservoir.translatedWorldPosition, normal, reservoir.body_area,
                 record, error_scale)) {
    return false;
  }
  reservoir.worldNormal = normal;
#if defined(PT_POINT_VALUES)
  // Without its material, which only a move that joins the point reads.
  surface = PtHitSurface(EyePlace(reservoir.translatedWorldPosition), normal, error_scale, 0.f);
  reservoir.rcWiPdf = 0.f;
#else
  surface = PtHitSurface(EyePlace(reservoir.translatedWorldPosition), normal, error_scale,
                         SurfaceTransmittance(FlagsAt(record, body_primitive, BodyPoint(reservoir.body.z))));
  precise const float share = RAB_SurfaceEvaluateBrdfPdf(surface, OctahedralDecode(reservoir.arriving));
  reservoir.rcWiPdf = share;
#endif
  return true;
}
#endif

RTXDI_PTReservoir RTXDI_UnpackPTReservoir(const RTXDI_PackedPTReservoir packed) {
  RTXDI_PTReservoir reservoir = PtLibraryUnpackReservoir(packed);
  reservoir.body.w = (packed.Data2.w >> 5) & (PT_BODY_MOVES | PT_BODY_BACK);
  if (reservoir.body.w == 0u) return reservoir;
  reservoir.body.xyz = packed.Data0.xyz;
  reservoir.arriving = packed.Data1.x;
#if PT_BODY_POINTS == 3
  reservoir.rcVertexLength = (packed.Data2.w >> 8) & 0xFu;
  reservoir.pathLength = (packed.Data2.w >> 12) & 0xFu;
  reservoir.body.w |= (packed.Data2.w >> 8) & 0xFF00u;
#if defined(PT_POINT_VALUES)
  reservoir.draw = (reservoir.body.y >> 28) & 7u;
  if (reservoir.draw >= (PT_SUN_DRAW & 7u)) reservoir.draw |= 8u;
  if ((reservoir.body.y >> 31) != 0u) reservoir.body.w |= PT_BODY_AFTER_MATTE;
#else
  reservoir.draw = reservoir.body.y >> 28;
#endif
  reservoir.body.y &= 0x0FFFFFFFu;
  reservoir.light = packed.Data1.y & 0xFFFFu;
#if defined(PT_POINT_VALUES)
  if ((packed.Data1.w >> 31) != 0u) reservoir.body.w |= PT_BODY_SHINE_DRAWN;
  reservoir.odds = asfloat(packed.Data1.w & 0x7FFFFFFFu);
#else
  reservoir.odds = asfloat(packed.Data1.w);
#endif
  RAB_Surface point_surface;
  if (!PtTakePoint(reservoir, point_surface)) {
    PtLoseBody(reservoir);
    return reservoir;
  }
  reservoir.partialJacobian *= reservoir.body_area;
#if defined(PT_POINT_VALUES)
  reservoir.arrives = asfloat(packed.Data2.xyz);
  reservoir.radiance = reservoir.arrives;
#else
  // The point's response to the light that arrives is today's (Falcor's f_k at load: Shift.slang:379).
  precise const float3 leaving = asfloat(packed.Data2.xyz) * reservoir.rcWiPdf;
  reservoir.radiance = leaving;
#endif
  return reservoir;
#else
  uint record;
  if (!BodyPlace(reservoir.body.xyz, (reservoir.body.w & PT_BODY_BACK) != 0u, reservoir.translatedWorldPosition, reservoir.worldNormal, reservoir.body_area, record)) {
    PtLoseBody(reservoir);
    return reservoir;
  }
#if defined(MUTANT_BODY_NO_AREA)
  reservoir.body_area = 1.f;  // tests only
#endif
  reservoir.partialJacobian *= reservoir.body_area;
#if !defined(MUTANT_BODY_LIGHT_LEAVING)
  // The point's response to the light that arrives, today's over the kept one (Falcor's f_k for a Lambert surface, whose colour
  // does not turn). Only where it differs, so that a second reader of the same frame changes no bit.
  RAB_Surface surface = RAB_EmptySurface();
  surface.normal = reservoir.worldNormal;
  surface.transmittance = SurfaceTransmittance(FlagsAt(record, body_primitive, BodyPoint(reservoir.body.z)));
  precise const float share = RAB_SurfaceEvaluateBrdfPdf(surface, OctahedralDecode(reservoir.arriving));
  if (share != reservoir.rcWiPdf) {
    reservoir.radiance *= (reservoir.rcWiPdf > 0.f) ? share / reservoir.rcWiPdf : 0.f;
#if !defined(MUTANT_BODY_SHARE_KEPT)
    reservoir.rcWiPdf = share;
#endif
  }
#endif
  return reservoir;
#endif
}

#if defined(PT_LAST_SCENE_BUILD)
// The point of its light a path ends at, as the new path drew it (PtPointNumbers; every light has one): the same two numbers wherever the path is moved,
// so a move's factor has no share of them: behind the kept point RTXDI counts a path by its random numbers
// (PT\InitialSamplingPathTracerContext.hlsli:351-356; the share in PT\HybridShift.hlsli:312 is for a lamp that is the kept point itself).
// `odds`: what the light found there is multiplied by, the record's; a picked sky's over the chance its map draws that point with now, which
// the record leaves out (pt_point_chance). By the direction as drawn: 1.5 % of the packed points lie in the texel beside.
float2 PtLightPoint(RTXDI_PTReservoir reservoir, out float odds) {
  odds = reservoir.odds;
#if defined(CONTROL_POINT_FRONT)
  return float2(0.f, 1.f);  // tests only: the sphere's point toward its centre, whatever the path's own was
#else
#if defined(MUTANT_POINT_SURFACE)
  const uint surface = reservoir.pathLength;  // tests only: the next surface's points
#else
  const uint surface = reservoir.pathLength - 1u;
#endif
  RTXDI_RandomSamplerState numbers = PtPointNumbers(RTXDI_GetRngForShading(reservoir), surface);
  numbers.index = 2u * reservoir.draw;
  RTXDI_SampledLightData at = RTXDI_SampledLightData_CreateInvalidData();
  if (reservoir.light == PT_PICKED_SKY) {
    odds = 0.f;
    if (PT_SKY_PICKED) {
      const EnvLightSample drawn = EnvSample(RTXDI_RandomlySelectLocalLightUV(numbers));
      if (drawn.pdf > 0.f) odds = reservoir.odds / drawn.pdf;
      RTXDI_SampledLightData_SetUVData(at, EnvSquare(drawn.direction));
    }
  } else {
    at.uvData = TorchPointWord(numbers);
  }
  return RTXDI_SampledLightData_GetUVDataFloat2(at);
#endif
}

// A path that goes on from its triangle to a numbered light seen from the point itself: the light arrives from where the light is
// now, or was (Falcor's TraceTemporalUpdate, branch 2: HybridShiftTraceRays.slang:205-213). No ray. `light_point`: PtLightPoint's.
void PtTurnToLight(inout RTXDI_PTReservoir reservoir, RAB_Surface surface, float2 light_point) {
  if (reservoir.light >= PT_LIGHT_GONE || reservoir.pathLength != reservoir.rcVertexLength + 1u) return;
  const RAB_LightSample light_sample = RAB_SamplePolymorphicLight(RAB_LoadLightInfo(reservoir.light, false), surface, light_point);
  if (light_sample.light == RTXDI_InvalidLightIndex) return;
#if defined(PT_POINT_VALUES)
  reservoir.arriving = OctahedralEncode(normalize(PT_LIGHT_SHOWN(light_sample) - surface.position));  // as PtSampleLight
#else
  reservoir.arriving = OctahedralEncode(normalize(light_sample.position - surface.position));
  reservoir.rcWiPdf = RAB_SurfaceEvaluateBrdfPdf(surface, OctahedralDecode(reservoir.arriving));
#endif
}

// The light a kept path's point, the triangle `from`, sends now, or while pt_asks_last sent then: the rest of the path walked again,
// its light looked up again. What no longer meets a surface, its lamp or the sky where the path did brings none; the path still counts
// (Shift.slang:179). The path's walk is RAB_PathTrace's: its functions in its order; a kept path has no roulette, whose chance stays
// in its weight. The first ray's direction is the stored one, never turned with the body; the later ones are drawn by the path's own
// numbers: RTXDI_GetRngForShading's place (PT\Reservoir.hlsli:196-208), three a surface. `light_point`, `odds`: PtLightPoint's. The sky comes with the
// new path's shares: the picked one with the pick's, the one its own ray left to with the ray's.
// src: Falcor@759aad0:Source/Modules/ReSTIRPathTracing/HybridShiftTraceRays.slang:205-291 TraceTemporalUpdate (Falcor's licence;
// written for our scene, not copied).
// With the hits' materials: the same walk in rt_pt_point_material.hlsli's PtShiftToPoint.
#if !defined(PT_POINT_VALUES)
void PtLightAnew(inout RTXDI_PTReservoir reservoir, RAB_Surface from, float2 light_point, float odds) {
  reservoir.radiance = 0.f;
  if (reservoir.light == PT_LIGHT_GONE || !(reservoir.rcWiPdf > 0.f)) return;
  from.albedo = HitAlbedo(from.position, from.normal);
  RTXDI_RandomSamplerState rng = RTXDI_GetRngForShading(reservoir);
#if defined(MUTANT_REPLAY_PLACE)
  rng.index += 3u * reservoir.rcVertexLength + 1u;  // tests only
#else
  rng.index += 3u * reservoir.rcVertexLength;
#endif
  float3 direction = OctahedralDecode(reservoir.arriving);
  float3 throughput = 1.f;
  const uint surfaces = reservoir.pathLength - reservoir.rcVertexLength - 1u;  // past the point
  [loop]
  for (uint met = 0u; met <= surfaces; ++met) {
    if (met == surfaces && reservoir.light != PT_SKY_LIGHT) {
      const RAB_LightSample light_sample = RAB_SamplePolymorphicLight(RAB_LoadLightInfo(reservoir.light, false), from, light_point);
      const float3 light = RAB_GetReflectedBsdfRadianceForSurface(RAB_LightSamplePosition(light_sample), light_sample.radiance, from) * light_sample.share;
      PT_NOTE(last_way, light_sample.position - from.position)
      PT_NOTE(last_normal, from.normal)
      if (any(light > 0.f) && RAB_GetConservativeVisibility(from, light_sample)) reservoir.radiance = throughput * light * odds;
      return;
    }
    if (met == 0u) {
      throughput = PtLobeColour(from) * reservoir.rcWiPdf;
    } else {
      RAB_SurfaceImportanceSampleBrdf(from, rng, direction);
      throughput *= PtClearOfFace(from, direction) ? PtLobeColour(from) : 0.f;
    }
    if (!any(throughput > 0.f)) return;
    const bool behind = dot(direction, from.normal) < 0.f;
    RayDesc ray;
    ray.Origin = behind ? from.behind : from.origin;
    ray.Direction = direction;
    ray.TMin = 0.f;
    ray.TMax = PT_REACH;
    start_card = from.face.soldier - 1u;
    TRACE_SURFACE(query, ray)
    const bool hit = query.CommittedStatus() != COMMITTED_NOTHING;
    if (met == surfaces) {
      if (!hit) reservoir.radiance = throughput * PtLeavingSky(from, direction, RAB_SurfaceEvaluateBrdfPdf(from, direction)) * reservoir.odds;
      return;
    }
    if (!hit) return;
    PT_NOTE(leaving_way, (met == 0u) ? query.CommittedRayT() : pt_note_leaving_way)
    const uint record = query.CommittedInstanceID() + query.CommittedGeometryIndex();
    const SurfacePoint surface_point =
        HitSurfacePoint(record, query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(), query.CommittedObjectToWorld3x4(), direction, HIT_CARD(query));
    PT_NOTE(met_cosine, abs(dot(direction, surface_point.face_normal)))
    // The haze on this part dims all behind it, as in the new path (RAB_PathTrace's `suffix_left`). Its own light is each frame's new
    // path's (rt_pt_initial.hlsl), never the reservoir's.
    throughput *= FogBetween(from.position, surface_point.position, false).left;
    from = PtHitSurface(surface_point.position, surface_point.face_normal, surface_point.error_scale, SurfaceTransmittance(COMMITTED_FLAGS(query)));
    from.face.soldier = HIT_CARD(query) + 1u;
    from.albedo = HitAlbedo(from.position, from.normal);
  }
}
#endif
#endif

void RTXDI_StorePTReservoir(const RTXDI_PTReservoir reservoir, RTXDI_ReservoirBufferParameters parameters, uint2 pixel, uint slot) {
  RTXDI_StorePackedPTReservoir(RTXDI_PackPTReservoir(reservoir), parameters, pixel, slot);
}

RTXDI_PTReservoir RTXDI_LoadPTReservoir(RTXDI_ReservoirBufferParameters parameters, uint2 pixel, uint slot) {
  RTXDI_PackedPTReservoir packed = RTXDI_LoadPackedPTReservoir(parameters, pixel, slot);
#if defined(PT_LAST_SCENE_BUILD)
  PT_NOTE(packed, packed)
#endif
#if defined(PT_LAST_NUMBERS)
  // The temporal pass: last frame's paths come with last frame's numbers; of this frame's new ones it asks whether last frame
  // could have made them.
  const bool on_body = ((packed.Data2.w >> 5) & PT_BODY_MOVES) != 0u;
  if (on_body && slot == g_Const.restirPT.bufferIndices.temporalResamplingInputBufferIndex) {
#if defined(MUTANT_BODY_NO_HISTORY)
    const uint now = BODY_NONE;  // tests only
#else
    const uint now = BodyNow(packed.Data0.x);
#endif
    if (now == BODY_NONE) {
      // Bits 5 and 6 go: no body is looked up.
      packed.Data2.w &= ~((PT_BODY_MOVES | PT_BODY_BACK) << 5);
      RTXDI_PTReservoir lost = RTXDI_UnpackPTReservoir(packed);
      PtLoseBody(lost);
      return lost;
    }
    packed.Data0.x = now;
  }
#endif
  RTXDI_PTReservoir reservoir = RTXDI_UnpackPTReservoir(packed);
#if defined(PT_LAST_SCENE_BUILD)
  if (slot == g_Const.restirPT.bufferIndices.temporalResamplingInputBufferIndex) {
    reservoir.kept = true;
    // In every frame, also in one without last frame's scene: what this pass stores has this frame's numbers.
#if defined(MUTANT_LIGHT_NUMBER_KEPT)
    if (reservoir.body.w != 0u && reservoir.light < PT_LIGHT_GONE && (g_Const.flags & PT_LAST_SCENE) != 0u) {  // tests only
#else
    if (reservoir.body.w != 0u && reservoir.light < PT_LIGHT_GONE) {
#endif
      const int light = RAB_TranslateLightIndex(reservoir.light, false);
      reservoir.light = (light == -1) ? PT_LIGHT_GONE : (uint)light;
      if (light == -1) reservoir.radiance = 0.f;
#if defined(PT_POINT_VALUES)
      if (light == -1) reservoir.arrives = 0.f;
#endif
    }
  }
#endif
#if defined(PT_LAST_NUMBERS) && !defined(MUTANT_BODY_NEW_IGNORED)
  if (reservoir.body.w != 0u && slot == g_Const.restirPT.bufferIndices.initialPathTracerOutputBufferIndex) {
    const uint last = BodyLast(reservoir.body.x);
    if (last != BODY_STILL && (last == BODY_NONE || BodyNow(last) != reservoir.body.x)) reservoir.body.w |= PT_BODY_NEW;
  }
#endif
#if defined(PT_LAST_NUMBERS) && defined(CONTROL_LIGHT_ANEW)
  // tests only: a kept path that ends at the sky or the sun, straight from its kept point: whether that way is still open.
  if (reservoir.body.w != 0u && reservoir.pathLength == reservoir.rcVertexLength + 1u && slot == g_Const.restirPT.bufferIndices.temporalResamplingInputBufferIndex) {
    const float3 direction = OctahedralDecode(reservoir.arriving);
    const float3 leaving = (dot(reservoir.worldNormal, direction) >= 0.f) ? reservoir.worldNormal : -reservoir.worldNormal;
    if (SURFACE_OCCLUDED(LeavingOrigin(EyePlace(reservoir.translatedWorldPosition), leaving, 64.f), direction, PT_REACH)) {
      reservoir.radiance = 0.f;
#if defined(PT_POINT_VALUES)
      reservoir.arrives = 0.f;
#endif
    }
  }
#endif
#if defined(PT_LAST_NUMBERS) && (defined(MUTANT_BODY_JACOBIAN_1) || defined(MUTANT_BODY_JACOBIAN_TURNED))
  // tests only: the move's factor 1, or upside down, where the point is joined to the pixel's own surface.
  if (reservoir.body.w != 0u && reservoir.rcVertexLength == 2u && slot == g_Const.restirPT.bufferIndices.temporalResamplingInputBufferIndex) {
    const float3 way = GlobalPlace(pt_today.position) - reservoir.translatedWorldPosition;
    const float today = saturate(dot(reservoir.worldNormal, normalize(way))) / dot(way, way);
#if defined(MUTANT_BODY_JACOBIAN_1)
    reservoir.partialJacobian = 1.f / today;
#else
    reservoir.partialJacobian = 1.f / (today * today * reservoir.partialJacobian);
#endif
  }
#endif
  return reservoir;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_RESERVOIR_HLSLI_
