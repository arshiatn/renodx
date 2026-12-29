/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A move of a path whose kept point is a triangle of a body, with the hits' real materials (PT_POINT_VALUES): Falcor's reconnection reads the
// point's material again, as the surface before it sees the point, and works out what it sends back, the share of the two ways to find a
// light and the test of the way back by it (Falcor@759aad0:Source/Modules/ReSTIRPathTracing/Shift.slang:170-174, :288, :362-379; Falcor's
// licence, written for our scene, not copied). RTXDI-Library 3.2 keeps the point's radiance as the first path saw it; its shift stays as
// it is (NVIDIA RTX SDKs License; build\downloads) and is called from in here. This software contains source code provided by NVIDIA Corporation.
// Order: the library's shift first, then the material, only where a joint is left.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_POINT_MATERIAL_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_POINT_MATERIAL_HLSLI_

#if defined(PT_POINT_VALUES)

// A path surface's words by its material, as RAB_PathTrace writes them: every reader makes the same slot of them.
void PtTakeSlot(inout RAB_Surface surface, HitMaterial material, uint record_flags, bool matte_before) {
  BendHitNormal(material, surface.view_direction);
  MaterialSlot slot = SlotOf(material, record_flags, surface.view_direction);
  const bool shineless = PtShineless(slot, matte_before);
  if (shineless) SlotWithoutShine(slot);
  surface.normal = slot.normal;
  surface.transmittance = slot.through;
  surface.albedo = slot.base;
  surface.specular_f0 = slot.f0;
  surface.roughness = slot.roughness;
  surface.slot = PtSlotWord(slot, material.opacity) | (shineless ? PT_SLOT_SHINELESS : 0u);
}

// The chance `surface`'s own draw has for `direction`, which widens the cone. A mirror's one direction is no joint's.
float PtDrawChance(RAB_Surface surface, float3 direction) {
  if (!RAB_IsSurfaceValid(surface)) return SlotDensity(PtSlotOf(surface), surface.view_direction, direction);
  return PtShines(surface) ? PtSharesOf(surface, PtLobesOf(surface), direction).density : PtMatteShare(surface, dot(surface.normal, direction));
}

#if defined(PT_LAST_SCENE_BUILD)
// The light that arrives now at a kept path's point `from`, or while pt_asks_last arrived there then: PtLightAnew's walk
// (rt_pt_reservoir.hlsli; its sources stand there) with the hits' materials. RTXDI_MakePTReservoir's `arrives`: without the point's own
// answer, whose 1 / pi stands here where the path goes on or ends in the sky. `cone`: at the point, the ray to it counted.
float3 PtArrivesAnew(RTXDI_PTReservoir path, RAB_Surface from, float2 light_point, float odds, PathCone cone) {
  if (path.light == PT_LIGHT_GONE) return 0.f;
  RTXDI_RandomSamplerState rng = RTXDI_GetRngForShading(path);
  // Three numbers a surface: the point's own draw begins here. Its direction is the stored one, its lobe the one its first number takes.
#if defined(MUTANT_REPLAY_PLACE)
  rng.index += 3u * (path.rcVertexLength - 1u) + 1u;  // tests only
#else
  rng.index += 3u * (path.rcVertexLength - 1u);
#endif
  float3 throughput = 1.f / 3.14159265f;
  bool matte_before = (path.body.w & PT_BODY_AFTER_MATTE) != 0u;
  const uint surfaces = path.pathLength - path.rcVertexLength - 1u;  // past the point
  [loop]
  for (uint met = 0u; met <= surfaces; ++met) {
    if (met == surfaces && path.light != PT_SKY_LIGHT) {
      const RAB_LightSample light_sample = RAB_SamplePolymorphicLight(RAB_LoadLightInfo(path.light, false), from, light_point);
      float3 light;
      if (met == 0u) {
        // The point's answer to it is PtPointValue's, with the sky's colours and its share.
        light = (path.light == PT_PICKED_SKY) ? throughput : light_sample.radiance;
      } else {
        light = throughput * RAB_GetReflectedBsdfRadianceForSurface(RAB_LightSamplePosition(light_sample), light_sample.radiance, from) * light_sample.share;
      }
      PT_NOTE(last_way, light_sample.position - from.position)
      PT_NOTE(last_normal, from.normal)
      return (light_sample.light != RTXDI_InvalidLightIndex && any(light > 0.f) && RAB_GetConservativeVisibility(from, light_sample)) ? light * odds : 0.f;
    }
    const float pick = RTXDI_GetNextRandom(rng);
    const float u = RTXDI_GetNextRandom(rng);
    const float w = RTXDI_GetNextRandom(rng);
    const MaterialSlot slot = PtSlotOf(from);
    float3 direction = OctahedralDecode(path.arriving);
    float density = SlotDensity(slot, from.view_direction, direction);
    bool mirrored = false;
    if (met > 0u) {
      float lobe_share;
      throughput *= SlotDraw(slot, from.view_direction, float3(pick, u, w), direction, density, lobe_share, mirrored);
    }
    if (!any(throughput > 0.f)) return 0.f;
    RayDesc ray;
    ray.Origin = (dot(direction, PT_SIDE_NORMAL(from)) < 0.f) ? from.behind : from.origin;
    ray.Direction = direction;
    ray.TMin = 0.f;
    ray.TMax = mirrored ? max(PT_REACH, 1.0e4f) : PT_REACH;
    start_card = from.face.soldier - 1u;
    TRACE_SURFACE(query, ray)
    const bool hit = query.CommittedStatus() != COMMITTED_NOTHING;
    if (met == surfaces) {
      if (hit) return 0.f;
      if (met > 0u) {
        if (mirrored) {
          throughput *= PT_SHINE_SKY(PT_LEAVING_PLACE(from), direction, false);
        } else {
          precise const float3 vertex = GlobalPlace(EyePlace(RAB_GetSurfaceWorldPos(from) + RAB_DISTANT_LIGHT_DISTANCE * direction));
          throughput *= PtLeavingSky(from, PtSkyVertexDirection(vertex, from), density);
        }
      }
      return throughput * path.odds;
    }
    if (!hit) return 0.f;
    PT_NOTE(leaving_way, (met == 0u) ? query.CommittedRayT() : pt_note_leaving_way)
    matte_before = matte_before || !(slot_unified && pick >= slot.matte) || from.roughness > PT_CAUSTIC_ROUGHNESS;
    cone = ScatteredCone(cone, mirrored ? 1e30f : density, 1.f, 1.f);  // its width alone is asked
    ConeReaches(query.CommittedRayT(), cone);
    const SurfacePoint surface_point = HitSurfacePoint(query.CommittedInstanceID() + query.CommittedGeometryIndex(), query.CommittedPrimitiveIndex(),
                                                       query.CommittedTriangleBarycentrics(), query.CommittedObjectToWorld3x4(), direction, HIT_CARD(query));
    PT_NOTE(met_cosine, abs(dot(direction, surface_point.face_normal)))
    // The haze on this part dims all behind it (RAB_PathTrace's `suffix_left`); its own light is each frame's new path's.
    throughput *= FogBetween(PT_LEAVING_PLACE(from), surface_point.position, false).left;
    from = PtHitSurface(surface_point.position, surface_point.face_normal, surface_point.error_scale, 0.f);
    from.face.soldier = HIT_CARD(query) + 1u;
    from.view_direction = -direction;
    PtTakeSlot(from, PT_READ_HIT_MATERIAL(query, surface_point, direction, cone), PT_HIT_FLAGS(query), matte_before);
  }
  return 0.f;
}
#endif

// The library's shift, for a point on a triangle with the point's answer behind it: path.radiance, for the library's target. `light_anew`
// (the temporal pass with last frame's scene): what arrives there is traced again too. Without it path.arrives stays as it is: the way
// back of a chosen path must not change what is stored.
void PtShiftToPoint(inout RAB_Surface surface, inout RTXDI_PTReservoir path, RTXDI_PTHybridShiftPerFrameParameters frame_parameters,
                    RTXDI_PTHybridShiftRuntimeParameters parameters, RTXDI_PTReconnectionParameters reconnection, inout float3 target,
                    inout float jacobian, inout RAB_PathTracerUserData user_data, bool light_anew) {
  const bool on_triangle = path.body.w != 0u && path.weightSum > 0.f;
  RAB_Surface point_surface = RAB_EmptySurface();
  uint record = 0u;
  uint primitive = 0u;
  float3x3 rows = 0.f;
  float least_footprint = 0.f;
#if defined(PT_LAST_SCENE_BUILD)
  float2 light_point = 0.f;
  float light_odds = 0.f;
#endif
  if (on_triangle) {
    PtTakePoint(path, point_surface);
    record = body_record;  // a replay's own points take their place (BodyStep)
    primitive = body_primitive;
    rows = body_rows;
#if defined(PT_LAST_SCENE_BUILD)
    if (light_anew) {
      if (path.light < PT_LIGHT_GONE) light_point = PtLightPoint(path, light_odds);
      PtTurnToLight(path, point_surface, light_point);
    }
#endif
    // The shift's own bar, drawn as the library draws it, by the surface and the eyes the shift is called with.
    RTXDI_PTReconnectionRuntimeParameters eyes;
    eyes.cameraPos = parameters.cameraPos;
    eyes.prevCameraPos = parameters.prevCameraPos;
    eyes.prevPrevCameraPos = parameters.prevPrevCameraPos;
    eyes.isPrevFrame = parameters.isPrevFrame;
    RTXDI_PathTracerRandomContext random = (RTXDI_PathTracerRandomContext)0;
    random.replayRandomSamplerState = RTXDI_CreateRandomSamplerFromDirectSeed(path.randomSeed, path.randomIndex);
    float most_density = 0.f;
    RTXDI_CalculateFootprintParameters(reconnection, eyes, surface, random, least_footprint, most_density);
    pt_cone = PtStartCone(surface);
  }
  RTXDI_ComputeHybridShift(surface, path, frame_parameters, parameters, reconnection, target, jacobian, user_data);
  if (!on_triangle) return;
  path.radiance = 0.f;
  if (!(jacobian > 0.f && any(target > 0.f))) return;
  const float3 way = point_surface.position - PT_LEAVING_PLACE(surface);
  const float way_length = length(way);
  const float3 toward = way / way_length;
  PathCone cone = ScatteredCone(pt_cone, PtDrawChance(surface, toward), 1.f, 1.f);  // its width alone is asked
  ConeReaches(way_length, cone);
  point_surface.view_direction = -toward;
  SurfacePoint place;
  place.position = point_surface.position;
  place.error_scale = 0.f;
  place.face_normal = point_surface.face_normal;
  place.turned = (path.body.w & PT_BODY_BACK) != 0u;
  const float2 barycentrics = BodyPoint(path.body.z);
  // A cluster has no instance of its own: the first of the processor's, whose moving values are 0 (rt_place.cs_6_5.hlsl).
  PtTakeSlot(point_surface,
             ReadHitMaterial(((path.body.x & BODY_CLUSTER) != 0u) ? 0u : path.body.x, record, primitive, barycentrics, rows, place, toward, cone.width, way_length, false),
             FlagsAt(record, primitive, barycentrics), (path.body.w & PT_BODY_AFTER_MATTE) != 0u);
#if defined(MUTANT_POINT_VIEW_KEPT)
  // tests only: the point answers toward one side whoever looks at it, as a path's first maker would have left it.
  point_surface.view_direction = point_surface.face_normal;
#endif
  const float3 direction = OctahedralDecode(path.arriving);
  const bool at_point = path.pathLength == path.rcVertexLength + 1u;
  if (reconnection.reconnectionMode == RTXDI_RESTIRPT_RECONNECTION_MODE_FOOTPRINT) {
    // The way back from the point must have been joined too, by the point's odds as it is seen now (Shift.slang:373-375). The library's
    // formula and its maker's two kinds of odds: a light's sample by RAB_SurfaceEvaluateBrdfPdf, the path's own ray by its draw's
    // (PT\HybridShift.hlsli:213-226, PT\InitialSamplingPathTracerContext.hlsli:91-97).
    const float chance = (at_point && path.light != PT_SKY_LIGHT) ? RAB_SurfaceEvaluateBrdfPdf(point_surface, direction)
                                                                  : SlotDensity(PtSlotOf(point_surface), point_surface.view_direction, direction);
    const float geometry = abs(dot(RAB_GetSurfaceNormal(surface), toward)) / (way_length * way_length);
    if (1.f / (geometry * chance) <= least_footprint) {
      jacobian = 0.f;
      return;
    }
  }
  const float3 value = PtPointValue(point_surface, direction, path.light, at_point);
#if defined(PT_LAST_SCENE_BUILD)
  // No ray where the point sends nothing on.
  if (light_anew) path.arrives = any(value > 0.f) ? PtArrivesAnew(path, point_surface, light_point, light_odds, cone) : 0.f;
#endif
  precise const float3 leaving = value * path.arrives;
  path.radiance = leaving;
}

void PtShiftPoint(inout RAB_Surface surface, inout RTXDI_PTReservoir path, RTXDI_PTHybridShiftPerFrameParameters frame_parameters,
                  RTXDI_PTHybridShiftRuntimeParameters parameters, RTXDI_PTReconnectionParameters reconnection, inout float3 target,
                  inout float jacobian, inout RAB_PathTracerUserData user_data) {
  PtShiftToPoint(surface, path, frame_parameters, parameters, reconnection, target, jacobian, user_data, false);
}
#undef RTXDI_ComputeHybridShift  // rt_pt_fade_number.hlsli's: PtShiftToPoint's own call has it
#define RTXDI_ComputeHybridShift PtShiftPoint

#endif  // PT_POINT_VALUES

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_POINT_MATERIAL_HLSLI_
