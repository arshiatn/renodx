/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Where the rays of a surface the depth buffer shows start (after rt_scene.hlsli and the includer's `view_projection` and `eye`: b3
// of rt_camera.hlsli, rt_bounce's own constants). Places are `place - eye`: the game lifts its ground, and float32 loses, by the
// map's own coordinates, so the heights and the errors below take the eye back in.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_START_PLACE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_START_PLACE_HLSLI_

// The projection's near plane (metres): clip z = a x clip w + b, |b| = near.
float NearPlane() {
  const float a = dot(view_projection[2].xyz, view_projection[3].xyz) / dot(view_projection[3].xyz, view_projection[3].xyz);
  return abs(view_projection[2].w - a * view_projection[3].w);
}

// How far a place unprojected from the depth buffer can lie from its surface (metres): 4 steps of a 24-bit depth there, each
// distance^2 / (near plane x 2^24), and 16 float32 steps of the place itself (SurfaceOffset's SURFACE_OFFSET_DERIVED, whose
// comment derives both; here the near plane is the projection's own).
float DepthPlaceError(float distance_to_camera) {
  return distance_to_camera * distance_to_camera * (4.f / 16777216.f) / NearPlane()
         + (length(eye.xyz) + length(sun[uint2(1, 0)].xyz) + distance_to_camera) * (16.f / 8388608.f);
}

// The sun texture's texel 1 (the camera), w: this, or more, where the ground is drawn off the traced one (rt_positions'
// ground_lifted: Attila); 1: nothing is, every other host's.
static const float GROUND_DRAWN_LIFTED = 2.f;
// The lift of Attila's ground vertex shaders (0x6ECB6C09 and its seven like, last lines), a vertex: height + sign(height) x
// GROUND_LIFT x saturate((flat distance to the camera - GROUND_LIFT_FROM) x GROUND_LIFT_RISE). In the world's units, the
// campaign's too.
static const float GROUND_LIFT = 0.09f;
static const float GROUND_LIFT_FROM = 20.f;
static const float GROUND_LIFT_RISE = 0.1f;
// Where on the traced ground the rays of drawn ground start: false, NVIDIA's place; true, straight below the drawn one.
#if defined(CONTROL_GROUND_START_BELOW)
static const bool GROUND_START_BELOW = true;
#else
static const bool GROUND_START_BELOW = false;
#endif

// Where the rays of the surface drawn at `position`, seen from `camera`, start: on the ground the traced surface the camera's ray meets, left as
// a path leaves a hit (LeavingOrigin; w: minus the distance to the camera, no offset of the depth buffer's is due),
// everything else as drawn (w its distance). The captures (rt_capture_terrain_*.hlsl) write the ground without the lift
// above height 0 and wholly lowered below it, so the traced ground does not move with the camera; the drawn one lies over it
// by the lift above 0 and by the rest of it below.
// Which pixel shows ground is asked of the scene: a short ray from over the pixel's place meets the traced ground, and the
// pixel's height is the drawn ground's there: the traced triangle's under the pixel and its corners' lifts between them (the
// game lifts vertices, metres apart). What is met first at the pixel's own place, or shows another height (a blade, a
// wall's foot, a rock), keeps its place.
// [NV: where the first hit is rasterised, the camera's ray meets the triangle the raster drew, by its id, and nothing else is asked:
// vk_lod_clusters render_hybridpath_hit.glsl:87-127; left as a path leaves a hit, RTXPT GBufferHelpers.hlsli:191-194
// (ComputeRayOrigin). Here the game's raster names no triangle, and the drawn ground lies off the traced one, so the ray goes on
// from the drawn place to the traced ground. OURS: which pixel is ground, for NVIDIA draws what it traces; how far off its height
// a pixel can lie: the place's own error along the camera's way, half the gap at most, nearer the drawn ground than the traced
// one; straight below where the way on ends at a wall's foot or past a crest.]
float4 TracedGroundPlace(float4 position, float3 camera) {
#if !defined(LAB_GROUND_DRAWN_LIFTED)  // tests only: a recording's camera texel is older than the mark
  if (sun[uint2(1, 0)].w < GROUND_DRAWN_LIFTED) return position;
#endif
#if defined(MUTANT_GROUND_START_ALL)
  return float4(position.x, position.y - GROUND_LIFT * saturate((distance(position.xz, camera.xz) - GROUND_LIFT_FROM) * GROUND_LIFT_RISE), position.zw);
#else
  const float3 to_camera = normalize(camera - position.xyz);
  // With what float32 loses of a clip z and w that hold the map's coordinates (each metre of clip z is `distance / near plane` metres
  // along the camera's way). [OURS] Half of it is the game's vertex shader: about eight roundings, each 0.41 x 2^-24 of its size
  // (standard deviation), together at most 2^-24 x |the camera|, two of them 2^-24 x (2 |camera| + distance). The other half is our
  // own inverse of the view-projection, made in float32 (anti_aliasing.hpp JitterCamera): the places it gives are off by 5 to
  // 10 mm at 200 m, all of a frame the same way. With exact places the first half alone takes 99.7 / 99.7 / 98.9 % of the plain
  // ground beyond 60 m (day1, night1, stress_1220), with today's 99.9 / 99.7 / 86 %, both halves 100 / 100 / 97 %.
  const float depth_error = DepthPlaceError(position.w) + (2.f * (length(eye.xyz) + length(camera)) + position.w) * (1.f / 8388608.f) * position.w / NearPlane();
  const float3 way = -2.f * depth_error * to_camera - float3(0.f, 1.5f * GROUND_LIFT, 0.f);  // as far down as the half gap below accepts
  RayDesc ray;
  ray.Origin = position.xyz + to_camera * depth_error;
  ray.Direction = normalize(way);
  ray.TMin = 0.f;
  ray.TMax = length(way);
  // Solid shapes alone, as StartPast.
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE & ~LEAVES & ~CARDS, ray);
  query.Proceed();
  if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return position;
  // All of the first ray query is read here, before the second: one alive at a time [AMD: RDNA performance guide, ray tracing].
  const uint below = query.CommittedInstanceID() + query.CommittedGeometryIndex();
  float3 built[3];
  TriangleCorners(below, query.CommittedPrimitiveIndex(), built[0], built[1], built[2]);
  const float3x4 to_world = query.CommittedObjectToWorld3x4();
  float3 corners[3];
  float3 lifts;  // the drawn corner's height over the traced one
  [unroll]
  for (uint corner = 0u; corner < 3u; ++corner) {
    const float3 place = mul(to_world, float4(built[corner], 1.f));
    corners[corner] = place;
#if defined(MUTANT_GROUND_START_EYE_HEIGHT)
    const float height = place.y;  // tests only: from the eye, not the map's
#else
    const float height = place.y + eye.y;
#endif
    lifts[corner] = GROUND_LIFT * ((height < 0.f ? 1.f : 0.f) + sign(height) * saturate((distance(place.xz, camera.xz) - GROUND_LIFT_FROM) * GROUND_LIFT_RISE));
  }
  const float3 one = corners[1] - corners[0];
  const float3 two = corners[2] - corners[0];
  const float3 across = cross(one, two);
  const float3 normal = normalize(across) * (across.y < 0.f ? -1.f : 1.f);
  if (normal.y < 0.1f) return position;
  const float2 flat = position.xz - corners[0].xz;
  const float2 along = float2(flat.y * two.x - flat.x * two.z, flat.x * one.z - flat.y * one.x) / across.y;  // the pixel's place in the triangle's two sides
  const float gap = lifts.x + dot(along, lifts.yz - lifts.x);
  const float height_below = corners[0].y + dot(along, float2(one.y, two.y));
#if defined(MUTANT_GROUND_START_HALF_GAP)
  const float off = 0.5f * gap;
#else
  const float off = min(depth_error * abs(dot(to_camera, normal)) / normal.y, 0.5f * gap);
#endif
  if (abs(position.y - gap - height_below) >= off) return position;  // no gap: drawn where it is traced
  // Straight below the drawn place, on the triangle met there.
  float3 start = LeavingOrigin(float3(position.x, height_below, position.z), normal,
                               4.f * (length(eye.xyz) + max(abs(position.x), max(abs(position.y), abs(position.z)))));
  if (!GROUND_START_BELOW) {
    // The pixel shows ground, so the camera's ray goes on to the traced ground: solid shapes alone (a blade between the two is
    // not what the pixel shows), no further than twice the way to the plane of the triangle below (past a crest it would land on
    // another hill). A wall's foot, a rock or nothing there: straight below.
    ray.Origin = position.xyz;
    ray.Direction = -to_camera;
    ray.TMax = 2.f * dot(position.xyz - corners[0], normal) / max(dot(to_camera, normal), 1.e-4f);
    SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) onward;
    onward.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE & ~LEAVES & ~CARDS, ray);
    onward.Proceed();
    if (onward.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
      const uint onward_record = onward.CommittedInstanceID() + onward.CommittedGeometryIndex();
      const SurfacePoint met = HitSurfacePoint(onward_record, onward.CommittedPrimitiveIndex(), onward.CommittedTriangleBarycentrics(),
                                               onward.CommittedObjectToWorld3x4(), ray.Direction);
      if (onward_record == below || met.face_normal.y > 0.7f) {
        start = LeavingOrigin(met.position, met.face_normal, met.error_scale);
      }
    }
  }
#if defined(MUTANT_GROUND_START_RAISED)
  start = 2.f * position.xyz - start;
#endif
  return float4(start, -position.w);
#endif
}

// Which flat soldier a pixel shows that the draw marked as one (TEXEL_FLAT_SOLDIER): the raster says that it is one, not which, for one draw holds
// hundreds [NV: vk_lod_clusters render_hybridpath_hit.glsl:87-127 has her raster name the instance]. A short ray along `way`, its camera's, through
// the drawn place `position` asks the boxes: the nearest card whose picture is solid there, else the nearest, else NO_CARD; of two within a step of
// the 24-bit depth of the place, which it can't tell apart, the first: a solid card before the drawn one would have been drawn (in the very same
// step the order of the draws decided, which nobody knows here). It commits nothing.
// [OURS OP-464: its length, twice the depth's error and 5 cm to each side, and that the first of two within a step counts.]
uint SoldierCardAt(float4 position, float3 way) {
#if defined(PT_LAST_SCENE_BUILD)
  if (pt_asks_last) return NO_CARD;  // no box is met there
#endif
#if defined(MUTANT_SOLDIER_UNKNOWN)
  return NO_CARD;  // tests only
#endif
  const float reach = 2.f * DepthPlaceError(position.w) + 0.05f;
  const float depth_step = position.w * position.w / (16777216.f * NearPlane());
  RayDesc ray;
  ray.Direction = normalize(way);
  ray.Origin = position.xyz - ray.Direction * reach;
  ray.TMin = 0.f;
  ray.TMax = 2.f * reach;
  uint nearest = NO_CARD;
  float nearest_off = 0.f;
  float nearest_t = 0.f;
  bool nearest_passes = false;
  SCENE_QUERY(RAY_FLAG_SKIP_TRIANGLES) query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, SOLIDS, ray);
  while (query.Proceed()) {
    float2 at;
    float t;
    uint picture;
    const uint record_index = query.CandidateInstanceID();
    const uint card = CardName(record_index, query.CandidateInstanceContributionToHitGroupIndex());
    const uint turn = CornerWord(card + CARD_TURN);
    if (!CardMet(query.CandidateObjectToWorld3x4(), turn, ray.Direction, query.CandidateObjectRayOrigin(), query.CandidateObjectRayDirection(), 0.f, ray.TMax, at, t,
                 picture)) continue;
    const bool passes = CardPasses(record_index, card, turn, picture, at);
    const float off = max(abs(t - reach) - depth_step, 0.f);
    if (nearest == NO_CARD || (passes && !nearest_passes) || (passes == nearest_passes && (off < nearest_off || (off == nearest_off && t < nearest_t)))) {
      nearest = card;
      nearest_off = off;
      nearest_t = t;
      nearest_passes = passes;
    }
  }
  return nearest;
}

// Off by default (ruling of 12-23): a player's passes start at the drawn place and carry none of the two rays above;
// GROUND_START_TRACED (lab builds: RENODX_TW_CONTROL_DEFINES) starts them on the traced ground. The reference's camera ray asks
// TracedGroundPlace itself, in every build.
float4 StartPlaceFrom(float4 position, float3 camera) {
#if defined(GROUND_START_TRACED)
  return TracedGroundPlace(position, camera);
#else
  return position;
#endif
}

float4 StartPlace(float4 position) {
  return StartPlaceFrom(position, sun[uint2(1, 0)].xyz);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_START_PLACE_HLSLI_
