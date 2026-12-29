/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The rays of tests.cpp through the helper's own functions. One text, a build a caller: ASK_GI ReSTIR GI's callback, ASK_PT the ReSTIR PT
// module's, ASK_REFERENCE the reference's rays, else rt_scene.hlsli's own. A reservoir's points are the map's, the other places from the eye.
#if defined(ASK_REFERENCE)
#include "../../src/games/twattila/dlaa_helper/rt_reference.hlsli"
#elif defined(ASK_GI)
#include "../../src/games/twattila/dlaa_helper/rt_scene.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_gi_bridge.hlsli"
#elif defined(ASK_PT)
#define FADE_NUMBER_KEPT  // as rt_rtxdi_pt_bridge.hlsli, which comes behind the scene here
#include "../../src/games/twattila/dlaa_helper/rt_scene.hlsli"
#define PT_REACH 1e7f
#define PT_EYE GlobalPlace(Camera())
#define PT_MINIMUM_THROUGHPUT 0.f
#define PT_ROULETTE_CONTINUE 1.f
#define PT_FIRST_SKY false
#define PT_AMBIENT_SKY false
#define PT_SKY_READ false
#define PT_SHINE_ON false
#define PT_GUIDE_F0(pixel) float3(0.f, 0.f, 0.f)
#define PT_MIRROR_BOUNCES 0u
#define PT_TORCH_TRIES 4u
#include "../../src/games/twattila/dlaa_helper/rt_rtxdi_pt_bridge.hlsli"
#else
#include "../../src/games/twattila/dlaa_helper/rt_scene.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_camera.hlsli"
#endif

struct Ask {
  float3 origin;
  float reach;
  float3 direction;
  uint kind;
  float3 stored_normal;  // a kept point's (KIND_TOWARD: the point is origin + direction x reach)
  uint card;             // passed over at the start, or KNOWN: the pixel's own answer
  uint2 pixel;
  uint pass_card;         // KIND_TOWARD: the card the pass passes over when it asks, another surface's
  uint unused;
};
struct Answer {
  uint status;
  uint card;
  float t;
  uint name;  // what the pixel's own short ray said (0xFFFFFFFF: no soldier)
  float3 place;
  float unused;
  float3 normal;
  float unused_too;
  float2 at;
  float2 unused_at;
};
static const uint KIND_NEAREST = 0u;
static const uint KIND_BLOCKED = 1u;
static const uint KIND_TOWARD = 2u;
static const uint KIND_SUN = 4u;    // the sun's own cards alone (smoke_scene)
static const uint KIND_AGAIN = 3u;  // the nearest hit, then from it toward `stored_normal` (a direction here) to the open
static const uint KIND_REFLECTED = 5u;  // the nearest hit as a reflection keeps it, then asked from `stored_normal` (a way from it here): 2 seen
static const uint KNOWN = 0xFFFFFFFEu;

StructuredBuffer<Ask> asks : register(t0, space9);
RWStructuredBuffer<Answer> answers : register(u0, space9);

#if defined(ASK_GI)
bool KeptPointSeen(float3 origin, DrawnFace face, float3 place, float3 normal) {
  RAB_Surface surface = (RAB_Surface)0;
  surface.position = origin;
  surface.face = face;
  return GiSampleVisible(surface, GlobalPlace(place), normal, REUSE_RAY_OFFSET);
}
#elif defined(ASK_PT)
bool KeptPointSeen(float3 origin, DrawnFace face, float3 place, float3 normal) {
  RAB_Surface surface = (RAB_Surface)0;
  surface.position = origin;
  surface.origin = origin;
  surface.behind = origin;
  surface.normal = normalize(place - origin);
  surface.view_depth = 1.f;
  surface.face = face;
  return PtVertexVisible(surface, GlobalPlace(place), normal);
}
#else
bool KeptPointSeen(float3 origin, DrawnFace face, float3 place, float3 normal) {
  const float3 way = place - origin;
#if !defined(ASK_REFERENCE)
  KnowSoldier(face);
#endif
  return !SampleHidden(origin, face, place, normal, normalize(way), length(way) - REUSE_RAY_OFFSET, REUSE_RAY_OFFSET);
}
#endif

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
  const uint index = (group.y * 1024u + group.x) * 64u + thread;
  uint count;
  uint stride;
  asks.GetDimensions(count, stride);
  if (index >= count) return;
  const Ask ask = asks[index];
  Answer answer = (Answer)0;
  answer.name = NO_CARD;
  answer.card = NO_CARD;
  SceneRayFlags();
  DrawnFace face = NO_DRAWN_FACE;
#if !defined(ASK_REFERENCE)
  if (ask.card == KNOWN) {
    face = DrawnFaceOf(geo_normals[ask.pixel], ask.pixel, 0u);
    DrawnFace known = face;
    KnowSoldier(known);
    answer.name = known.soldier - 1u;
    if (ask.kind == KIND_SUN && face.soldier != 0u) {
      const float4 position = positions[ask.pixel];
      answer.name = SoldierCardAt(position, position.xyz - sun[uint2(1, 0)].xyz);
    }
  }
#endif
  start_card = (ask.card == KNOWN) ? answer.name : ask.card;
  if (ask.kind == KIND_TOWARD) {
    start_card = ask.pass_card;
#if !defined(ASK_REFERENCE)
    if (ask.card < KNOWN) {  // the pixel with its true name
      face = DrawnFaceOf(geo_normals[ask.pixel], ask.pixel, 0u);
      face.soldier = ask.card + 1u;
    }
#endif
  }
  RayDesc ray;
  ray.Origin = ask.origin;
  ray.Direction = ask.direction;
  ray.TMin = 0.f;
  ray.TMax = ask.reach;
  if (ask.kind == KIND_NEAREST || ask.kind == KIND_AGAIN || ask.kind == KIND_REFLECTED) {
#if defined(ASK_REFERENCE)
    uint overflow = 0u;
    uint record_index;
    float3 normal;
    SurfacePoint hit_point;
    bool inside;
    float hit_t;
    if (RefNearest(ask.origin, ask.direction, ask.reach, NO_GRASS_SMOKE, hit_t, record_index, normal, hit_point, inside, overflow)) {
      answer.status = 1u;
      answer.card = ref_met_card;
      answer.t = hit_t;
      answer.place = hit_point.position;
      answer.normal = hit_point.face_normal;
      if (ask.kind == KIND_AGAIN) {
        start_card = ref_met_card;
        answer.status = RefBlocked(hit_point.position, ask.stored_normal, 1e5f, NO_GRASS_SMOKE, overflow) ? 1u : 2u;
      }
    }
#else
    const SurfaceHit hit = TraceSurface(ray, NO_GRASS_SMOKE);
    if (hit.status != COMMITTED_NOTHING) {
      const SurfacePoint hit_point = HitSurfacePoint(hit.instance_id + hit.geometry_index, hit.primitive_index, hit.barycentrics, hit.object_to_world, ask.direction, hit.card);
      answer.status = 1u;
      answer.card = hit.card;
      answer.t = hit.ray_t;
      answer.place = hit_point.position;
      answer.normal = hit_point.face_normal;
      answer.at = hit.barycentrics;
      if (ask.kind == KIND_AGAIN) {
        start_card = hit.card;
        const float3 start = LeavingOrigin(hit_point.position, (dot(ask.stored_normal, hit_point.face_normal) >= 0.f) ? hit_point.face_normal : -hit_point.face_normal,
                                           hit_point.error_scale);
        answer.status = SURFACE_OCCLUDED(start, ask.stored_normal, 1e5f) ? 1u : 2u;
      } else if (ask.kind == KIND_REFLECTED) {
        start_card = hit.card;  // as PathRadiance at its hit
        const float3 kept_normal = KeepsHitNormal(false) ? hit_point.face_normal : 0.f;
        answer.status = KeptPointSeen(hit_point.position + ask.stored_normal, face, hit_point.position, kept_normal) ? 2u : 1u;
      }
    }
#endif
  } else if (ask.kind == KIND_BLOCKED) {
#if defined(ASK_REFERENCE)
    uint overflow = 0u;
    answer.status = RefBlocked(ask.origin, ask.direction, ask.reach, NO_GRASS_SMOKE, overflow) ? 1u : 0u;
#else
    answer.status = Occluded(ask.origin, ask.direction, ask.reach, NO_GRASS_SMOKE) ? 1u : 0u;
    // The torches' and the fog's name for it says the same.
    if ((OCCLUDED_KIND_A(ask.origin, ask.direction, ask.reach, NO_GRASS_SMOKE) ? 1u : 0u) != answer.status) answer.status = 3u;
#endif
#if !defined(ASK_REFERENCE)
  } else if (ask.kind == KIND_SUN) {
    answer.status = SunCardsBlock(ask.origin, ask.direction, ask.reach) ? 1u : 0u;
    if ((SmokeTransmittance(ask.origin, ask.direction, ask.reach) == 0.f ? 1u : 0u) != answer.status) answer.status = 3u;
#endif
  } else {
    answer.status = KeptPointSeen(ask.origin, face, ask.origin + ask.direction * ask.reach, ask.stored_normal) ? 0u : 1u;
  }
  answers[index] = answer;
}
