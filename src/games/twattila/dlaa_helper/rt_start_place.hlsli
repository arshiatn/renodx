/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Where the rays of a surface the depth buffer shows start (after rt_scene.hlsli and the includer's `view_projection`: b3 of
// rt_camera.hlsli, rt_bounce's own constants).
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
         + (length(sun[uint2(1, 0)].xyz) + distance_to_camera) * (16.f / 8388608.f);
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
// [NV: the start is the camera ray's hit, the first surface met, NRD-Sample TraceOpaque.cs.hlsl:473 (0 to INF), :491, :665;
// RTXPT GBufferHelpers.hlsli:191-194 (ComputeRayOrigin). Here the ray goes on from the drawn place, which the raster shows it
// reaches. OURS: which pixel is ground, for NVIDIA draws what it traces and needs no such question; how far off its height a
// pixel can lie: the depth's and the vertex shader's rounding along the camera's way, half the gap at most, nearer the drawn
// ground than the traced one.]
float4 StartPlaceFrom(float4 position, float3 camera) {
#if !defined(CONTROL_GROUND_START_DRAWN)
#if !defined(LAB_GROUND_DRAWN_LIFTED)  // tests only: a recording's camera texel is older than the mark
  if (sun[uint2(1, 0)].w < GROUND_DRAWN_LIFTED) return position;
#endif
#if defined(MUTANT_GROUND_START_ALL)
  return float4(position.x, position.y - GROUND_LIFT * saturate((distance(position.xz, camera.xz) - GROUND_LIFT_FROM) * GROUND_LIFT_RISE), position.zw);
#else
  const float3 to_camera = normalize(camera - position.xyz);
  // With what the game's own vertex shader rounds: clip z and w are float32 sums of terms up to |the place| + |the camera|, some
  // 1000 m, near all of which cancels. Two standard deviations of those roundings: 2^-23 of that size, each metre of clip z
  // `distance / near plane` metres along the camera's way. [OURS] Measured on plain ground beyond 60 m (Attila day1, night1,
  // stress_1220): off by -6 to 12 depth steps; four steps alone took 95 / 80 / 33 % of it as ground, with this 100 / 100 / 97 %.
  const float depth_error = DepthPlaceError(position.w) + (2.f * length(camera) + position.w) * (1.f / 8388608.f) * position.w / NearPlane();
  const float3 way = -2.f * depth_error * to_camera - float3(0.f, 1.5f * GROUND_LIFT, 0.f);  // as far down as the half gap below accepts
  RayDesc ray;
  ray.Origin = position.xyz + to_camera * depth_error;
  ray.Direction = normalize(way);
  ray.TMin = 0.f;
  ray.TMax = length(way);
  // Solid shapes alone, as StartPast.
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE & ~LEAVES, ray);
  query.Proceed();
  if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return position;
  const uint corners_at = (records[query.CommittedInstanceID() + query.CommittedGeometryIndex()].y + query.CommittedPrimitiveIndex()) * 36u;
  const float3x4 to_world = query.CommittedObjectToWorld3x4();
  float3 corners[3];
  float3 lifts;  // the drawn corner's height over the traced one
  [unroll]
  for (uint corner = 0u; corner < 3u; ++corner) {
    const float3 place = mul(to_world, float4(asfloat(position_pool.Load3(corners_at + corner * 12u)), 1.f));
    corners[corner] = place;
    lifts[corner] = GROUND_LIFT * ((place.y < 0.f ? 1.f : 0.f) + sign(place.y) * saturate((distance(place.xz, camera.xz) - GROUND_LIFT_FROM) * GROUND_LIFT_RISE));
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
  float3 start;
  if (GROUND_START_BELOW) {
    start = LeavingOrigin(float3(position.x, height_below, position.z), normal, 4.f * max(abs(position.x), max(abs(position.y), abs(position.z))));
  } else {
    ray.Origin = position.xyz;
    ray.Direction = -to_camera;
    ray.TMax = 1.e4f;
    SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) onward;
    onward.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE | GRASS, ray);
    while (onward.Proceed()) {
      if (CANDIDATE_PASSES(onward)) onward.CommitNonOpaqueTriangleHit();
    }
    if (onward.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return position;
    const SurfacePoint met = HitSurfacePoint(onward.CommittedInstanceID() + onward.CommittedGeometryIndex(), onward.CommittedPrimitiveIndex(),
                                             onward.CommittedTriangleBarycentrics(), onward.CommittedObjectToWorld3x4(), ray.Direction);
    start = LeavingOrigin(met.position, met.face_normal, met.error_scale);
  }
#if defined(MUTANT_GROUND_START_RAISED)
  start = 2.f * position.xyz - start;
#endif
  return float4(start, -position.w);
#endif
#else
  return position;
#endif
}

float4 StartPlace(float4 position) {
  return StartPlaceFrom(position, sun[uint2(1, 0)].xyz);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_START_PLACE_HLSLI_
