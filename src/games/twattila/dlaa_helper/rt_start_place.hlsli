/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Where the rays of a surface the depth buffer shows start (after rt_scene.hlsli and the includer's `view_projection`: b3 of
// rt_camera.hlsli, rt_bounce's own constants).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_START_PLACE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_START_PLACE_HLSLI_

// How far a place unprojected from the depth buffer can lie from its surface (metres): 4 steps of a 24-bit depth there, each
// distance^2 / (near plane x 2^24), and 16 float32 steps of the place itself (SurfaceOffset's SURFACE_OFFSET_DERIVED, whose
// comment derives both; here the near plane is the projection's own: clip z = a x clip w + b, |b| = near).
float DepthPlaceError(float distance_to_camera) {
  const float a = dot(view_projection[2].xyz, view_projection[3].xyz) / dot(view_projection[3].xyz, view_projection[3].xyz);
  const float near_plane = abs(view_projection[2].w - a * view_projection[3].w);
  return distance_to_camera * distance_to_camera * (4.f / 16777216.f) / near_plane
         + (length(sun[uint2(1, 0)].xyz) + distance_to_camera) * (16.f / 8388608.f);
}

// A quarter of a pixel at `position` (metres): NRD-Sample's PT_SHADOW_RAY_OFFSET (Shared.hlsli:117).
float QuarterPixel(float3 position) {
  return 0.25f * abs(dot(float4(position, 1.f), view_projection[3])) * 2.f / (float(height) * length(view_projection[1].xyz));
}

// The height under `place` of the plane of the triangle `met` lies on, HitNormal's `normal` (normal.y > 0).
float PlaneHeight(float3 met, float3 normal, float3 place) {
  return met.y + dot(normal.xz, met.xz - place.xz) / normal.y;
}

// The sun texture's texel 1 (the camera), w: this, or more, where the ground is drawn off the traced one (rt_positions'
// ground_lifted: Attila); 1: nothing is, every other host's.
static const float GROUND_DRAWN_LIFTED = 2.f;
// The lift of Attila's ground vertex shaders (0x6ECB6C09 and its seven like, last lines): height + sign(height) x GROUND_LIFT x
// saturate((flat distance to the camera - GROUND_LIFT_FROM) x GROUND_LIFT_RISE). In the world's units, the campaign's too.
static const float GROUND_LIFT = 0.09f;
static const float GROUND_LIFT_FROM = 20.f;
static const float GROUND_LIFT_RISE = 0.1f;

// Where the rays of the surface drawn at `position` start: on the ground the traced triangle straight below, left as a path
// leaves a hit (LeavingOrigin; w: minus the distance to the camera, no offset of the depth buffer's is due), everything else
// as drawn (w its distance). The captures (rt_capture_terrain_*.hlsl) write the ground without the lift above height 0
// and wholly lowered below it, so the traced ground does not move with the camera; the drawn one lies over it by the lift's
// share above 0 and by the rest of it below.
// Which pixel shows ground is asked of the scene: a short ray from over the pixel's place to past the place the ground would
// have. The ground there is all it meets, or the pixel shows something else, met first. And a ray along the camera's way
// meets nothing else at the pixel's place: a blade, a cut-out or a wall's foot lower than the lift shows itself.
// [NV: a ray starts on the traced surface, NRD-Sample TraceOpaque.cs.hlsl:473, :491, :665; RTXPT GBufferHelpers.hlsli:191-194.
// OURS: straight down, not on along the camera's way as theirs: at a flat view that way meets the ground metres behind the
// place drawn there (R-2613); how far off its surface a place can lie: DepthPlaceError along the camera's way, past 500 m more
// than the lift, and a quarter pixel, for the depth is the picture's jittered one (Attila: 0.03 to 0.22 pixel); 4 times the
// error scale of a point on a triangle, for the height comes from the triangle's plane, not from its corners.]
float4 StartPlace(float4 position) {
#if !defined(CONTROL_GROUND_START_DRAWN)
#if !defined(LAB_GROUND_DRAWN_LIFTED)  // tests only: a recording's camera texel is older than the mark
  if (sun[uint2(1, 0)].w < GROUND_DRAWN_LIFTED) return position;
#endif
  const float3 camera = sun[uint2(1, 0)].xyz;
  const float lifted = GROUND_LIFT * saturate((distance(position.xz, camera.xz) - GROUND_LIFT_FROM) * GROUND_LIFT_RISE);
  const float gap = (position.y > 0.f) ? lifted : GROUND_LIFT - lifted;
  // Between the two lifted halves no ground is drawn (the campaign's sea lies there, at 0).
  if (gap <= 0.f || abs(position.y) <= max(lifted, 1.0001659e-3f)) return position;
#if defined(MUTANT_GROUND_START_ALL)
  return float4(position.x, position.y - gap, position.zw);
#else
  const float3 to_camera = normalize(camera - position.xyz);
  const float depth_error = DepthPlaceError(position.w);
  const float quarter_pixel = QuarterPixel(position.xyz);
  const float3 way = -2.f * depth_error * to_camera - float3(0.f, quarter_pixel + 1.5f * gap, 0.f);  // as far down as the half gap below accepts
  RayDesc ray;
  ray.Origin = position.xyz + to_camera * depth_error + float3(0.f, quarter_pixel, 0.f);
  ray.Direction = normalize(way);
  ray.TMin = 0.f;
  ray.TMax = length(way);
  // Solid shapes alone, as StartPast.
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE & ~LEAVES, ray);
  query.Proceed();
  if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return position;
  const float3 normal = HitNormal(query.CommittedInstanceID() + query.CommittedGeometryIndex(), query.CommittedPrimitiveIndex(), ray.Direction,
                                  query.CommittedObjectToWorld3x4());
  if (normal.y < 0.1f) return position;
  // The met triangle's plane straight below the pixel; half the gap: nearer the ground's place than the drawn one.
  const float height_below = PlaneHeight(ray.Origin + ray.Direction * query.CommittedRayT(), normal, position.xyz);
  if (abs(height_below - (position.y - gap)) > 0.5f * gap) return position;
#if !defined(MUTANT_GROUND_START_NOT_SHOWN)
  ray.TMax = 2.f * (depth_error + quarter_pixel);
  ray.Origin = position.xyz + to_camera * (0.5f * ray.TMax);
  ray.Direction = -to_camera;
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) shown;
  shown.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE | GRASS, ray);
  while (shown.Proceed()) {
    if (CANDIDATE_PASSES(shown)) shown.CommitNonOpaqueTriangleHit();
  }
  if (shown.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
    const uint record = shown.CommittedInstanceID() + shown.CommittedGeometryIndex();
    const float3 shown_normal = HitNormal(record, shown.CommittedPrimitiveIndex(), ray.Direction, shown.CommittedObjectToWorld3x4());
    if (((records[record].z >> 16) & RECORD_MASKED) != 0u || shown_normal.y < 0.1f
        || abs(PlaneHeight(ray.Origin + ray.Direction * shown.CommittedRayT(), shown_normal, position.xyz) - height_below) > 0.5f * gap) {
      return position;
    }
  }
#endif
#if defined(MUTANT_GROUND_START_RAISED)
  const float height = 2.f * position.y - height_below;
#else
  const float height = height_below;
#endif
  return float4(LeavingOrigin(float3(position.x, height, position.z), normal, 4.f * max(abs(position.x), max(abs(position.y), abs(position.z)))), -position.w);
#endif
#else
  return position;
#endif
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_START_PLACE_HLSLI_
