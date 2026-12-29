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

// A triangle a path meets: what ReadHitMaterial asks of it. `ray_length`: metres from where the ray to it left.
struct PtMetTriangle {
  uint instance;
  uint record;
  uint primitive;
  float2 barycentrics;
  float3x3 rows;
  SurfacePoint place;
  float3 ray;
  float ray_length;
  bool card;
};

// The library's shift, for a point on a triangle with the point's answer behind it: path.radiance, for the library's target. `light_anew`
// (the temporal pass with last frame's scene): what arrives there now, or while pt_asks_last arrived there then, is traced again too:
// PtLightAnew's walk (rt_pt_reservoir.hlsli; its sources stand there) with the hits' materials. Without it path.arrives stays as it is: the
// way back of a chosen path must not change what is stored.
// The point and the surfaces past it are read at one place in the program: a copy of the materials' code is a third of a pass.
void PtShiftToPoint(inout RAB_Surface surface, inout RTXDI_PTReservoir path, RTXDI_PTHybridShiftPerFrameParameters frame_parameters,
                    RTXDI_PTHybridShiftRuntimeParameters parameters, RTXDI_PTReconnectionParameters reconnection, inout float3 target,
                    inout float jacobian, inout RAB_PathTracerUserData user_data, bool light_anew) {
  const bool on_triangle = path.body.w != 0u && path.weightSum > 0.f;
  RAB_Surface from = RAB_EmptySurface();  // the point, then the surfaces past it
  PtMetTriangle met = (PtMetTriangle)0;
  float least_footprint = 0.f;
#if defined(PT_LAST_SCENE_BUILD)
  float2 light_point = 0.f;
  float light_odds = 0.f;
#endif
  if (on_triangle) {
    PtTakePoint(path, from);
    // Now: a replay's own points take their place (BodyStep). A cluster has no instance of its own: the first of the processor's, whose
    // moving values are 0 (rt_place.cs_6_5.hlsl).
    met.instance = ((path.body.x & BODY_CLUSTER) != 0u) ? 0u : path.body.x;
    met.record = body_record;
    met.primitive = body_primitive;
    met.barycentrics = BodyPoint(path.body.z);
    met.rows = body_rows;
#if defined(PT_LAST_SCENE_BUILD)
    if (light_anew) {
      if (path.light < PT_LIGHT_GONE) light_point = PtLightPoint(path, light_odds);
      PtTurnToLight(path, from, light_point);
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
  const float3 way = from.position - PT_LEAVING_PLACE(surface);
  met.ray_length = length(way);
  met.ray = way / met.ray_length;
  met.place.position = from.position;
  met.place.face_normal = from.face_normal;
  PathCone cone = ScatteredCone(pt_cone, PtDrawChance(surface, met.ray), 1.f, 1.f);  // its width alone is asked, here and below
  bool matte_before = (path.body.w & PT_BODY_AFTER_MATTE) != 0u;
  const bool at_point = path.pathLength == path.rcVertexLength + 1u;
  float3 value = 0.f;
#if defined(PT_LAST_SCENE_BUILD)
  const uint surfaces = path.pathLength - path.rcVertexLength - 1u;  // past the point
  RTXDI_RandomSamplerState rng = RTXDI_GetRngForShading(path);
  // Three numbers a surface: the point's own draw begins here. Its direction and its lobe's kind are the stored ones.
#if defined(MUTANT_REPLAY_PLACE)
  rng.index += 3u * (path.rcVertexLength - 1u) + 1u;  // tests only
#else
  rng.index += 3u * (path.rcVertexLength - 1u);
#endif
  float3 throughput = 1.f / 3.14159265f;  // the rest of the point's draw is PtPointValue's and the odds'
  [loop]
  for (uint past = 0u; past <= surfaces; ++past) {
#else
  const uint past = 0u;
  {
#endif
    ConeReaches(met.ray_length, cone);
    from.view_direction = -met.ray;
    PtTakeSlot(from,
               ReadHitMaterial(met.instance, met.record, met.primitive, met.barycentrics, met.rows, met.place, met.ray, cone.width, met.ray_length, met.card),
               FlagsAt(met.record, met.primitive, met.barycentrics), matte_before);
    if (past == 0u) {
#if defined(MUTANT_POINT_VIEW_KEPT)
      from.view_direction = from.face_normal;  // tests only: the point answers toward one side whoever looks at it
#endif
      const float3 arriving = OctahedralDecode(path.arriving);
      if (reconnection.reconnectionMode == RTXDI_RESTIRPT_RECONNECTION_MODE_FOOTPRINT) {
        // The way back from the point must have been joined too, by the point's odds as it is seen now (Shift.slang:373-375). The library's
        // formula and its maker's two kinds of odds: a light's sample by RAB_SurfaceEvaluateBrdfPdf, the path's own ray by its draw's
        // (PT\HybridShift.hlsli:213-226, PT\InitialSamplingPathTracerContext.hlsli:91-97).
        const float chance = (at_point && path.light != PT_SKY_LIGHT) ? RAB_SurfaceEvaluateBrdfPdf(from, arriving)
                                                                      : SlotDensity(PtSlotOf(from), from.view_direction, arriving);
        const float geometry = abs(dot(RAB_GetSurfaceNormal(surface), met.ray)) / (met.ray_length * met.ray_length);
        if (1.f / (geometry * chance) <= least_footprint) {
          jacobian = 0.f;
          return;
        }
      }
      value = PtPointValue(from, arriving, path.light, at_point);
#if defined(PT_LAST_SCENE_BUILD)
      if (light_anew) path.arrives = 0.f;
      if (!light_anew || path.light == PT_LIGHT_GONE || !any(value > 0.f)) break;  // no ray where the point sends nothing on
    }
    if (past == surfaces && path.light != PT_SKY_LIGHT) {
      const RAB_LightSample light_sample = RAB_SamplePolymorphicLight(RAB_LoadLightInfo(path.light, false), from, light_point);
      float3 light;
      if (past == 0u) {
        // The point's answer to it is PtPointValue's, with the sky's colours and its share.
        light = (path.light == PT_PICKED_SKY) ? throughput * PtWaterLeft(from, OctahedralDecode(path.arriving), PT_REACH) : light_sample.radiance;
      } else {
        light = throughput * RAB_GetReflectedBsdfRadianceForSurface(RAB_LightSamplePosition(light_sample), light_sample.radiance, from) * light_sample.share;
      }
      PT_NOTE(last_way, light_sample.position - from.position)
      PT_NOTE(last_normal, from.normal)
      if (light_sample.light != RTXDI_InvalidLightIndex && any(light > 0.f) && RAB_GetConservativeVisibility(from, light_sample)) path.arrives = light * light_odds;
      break;
    }
    const float pick = RTXDI_GetNextRandom(rng);
    const float u = RTXDI_GetNextRandom(rng);
    const float w = RTXDI_GetNextRandom(rng);
    const MaterialSlot slot = PtSlotOf(from);
    float3 direction = OctahedralDecode(path.arriving);
    float density = SlotDensity(slot, from.view_direction, direction);
    bool mirrored = false;
    if (past > 0u) {
      float lobe_share;
      throughput *= SlotDraw(slot, from.view_direction, float3(pick, u, w), direction, density, lobe_share, mirrored);
    }
    if (!any(throughput > 0.f)) break;
    RayDesc ray;
    ray.Origin = (dot(direction, PT_SIDE_NORMAL(from)) < 0.f) ? from.behind : from.origin;
    ray.Direction = direction;
    ray.TMin = 0.f;
    ray.TMax = mirrored ? max(PT_REACH, 1.0e4f) : PT_REACH;
    start_card = from.face.soldier - 1u;
    TRACE_SURFACE(query, ray)
    const bool hit = query.CommittedStatus() != COMMITTED_NOTHING;
    if (hit == (past == surfaces)) break;  // the sky's path ends in the sky, any other goes on
    if (!hit) {
      if (mirrored) {
        throughput *= PT_SHINE_SKY(PT_LEAVING_PLACE(from), direction, false) * PtWaterLeft(from, direction, ray.TMax);
      } else if (past > 0u) {
        precise const float3 vertex = GlobalPlace(EyePlace(RAB_GetSurfaceWorldPos(from) + RAB_DISTANT_LIGHT_DISTANCE * direction));
        throughput *= PtLeavingSky(from, PtSkyVertexDirection(vertex, from), density);
      } else {
        throughput *= PtWaterLeft(from, direction, PT_REACH);  // the point's sky without the water is PtPointValue's
      }
      path.arrives = throughput * path.odds;
      break;
    }
    PT_NOTE(leaving_way, (past == 0u) ? query.CommittedRayT() : pt_note_leaving_way)
    // The point's own lobe as the path drew it, not as its number would choose by today's view (Falcor's componentType2, Shift.slang:356-359).
    const bool shine_drawn = (past == 0u) ? ((path.body.w & PT_BODY_SHINE_DRAWN) != 0u) : (slot_unified && pick >= slot.matte);
    matte_before = matte_before || !shine_drawn || from.roughness > PT_CAUSTIC_ROUGHNESS;
    cone = ScatteredCone(cone, mirrored ? 1e30f : density, 1.f, 1.f);
    met.instance = query.CommittedInstanceIndex();
    met.record = query.CommittedInstanceID() + query.CommittedGeometryIndex();
    met.primitive = query.CommittedPrimitiveIndex();
    met.barycentrics = PT_HIT_BARYCENTRICS(query);
    met.rows = (float3x3)query.CommittedObjectToWorld3x4();
    met.place = HitSurfacePoint(met.record, met.primitive, query.CommittedTriangleBarycentrics(), query.CommittedObjectToWorld3x4(), direction, HIT_CARD(query));
    met.ray = direction;
    met.ray_length = query.CommittedRayT();
    met.card = HIT_CARD(query) != NO_CARD;
    PT_NOTE(met_cosine, abs(dot(direction, met.place.face_normal)))
    // The haze on this part dims all behind it (RAB_PathTrace's `suffix_left`); its own light is each frame's new path's.
    throughput *= FogBetween(PT_LEAVING_PLACE(from), met.place.position, false).left;
#if !defined(MUTANT_WATER_NOT_ANEW)  // tests only
    // The water on it too, on the straight way: a path that met a sheet as a surface behind its point has no body (pt_named_crossed).
    const float3 way_on = met.place.position - PT_LEAVING_PLACE(from);
    const float way_length = max(length(way_on), 1e-6f);
    throughput *= PtWaterLeft(from, way_on / way_length, way_length);
#endif
    from = PtHitSurface(met.place.position, met.place.face_normal, met.place.error_scale, 0.f);
    from.face.soldier = HIT_CARD(query) + 1u;
#else
    }
#endif
  }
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
