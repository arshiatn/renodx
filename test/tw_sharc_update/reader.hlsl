/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp part 5: the shipped reader (rt_sharc_path.hlsli PathRadiance) from a point of the ball's wall, evenly drawn, along a
// cosine ray: its light, and the first ray's length with the scatter it was given, for the gates.
// With REFLECT the reflections' build of it: no roulette, a reflection's ray.
#if !defined(REFLECT)
#define PATH_ROULETTE
#endif
#include "./rt_path.hlsli"

cbuffer Reader : register(b1, space7) {
  float reader_colour;  // the first surface's, for the roulette alone
  uint reader_lobes;    // 1: the first scatter's density and roughness drawn too, as a reflection's
};
RWStructuredBuffer<float4> reader_sums : register(u1, space7);  // a pixel's light over the frames, the paths
RWStructuredBuffer<float4> reader_rays : register(u2, space7);  // this frame's: light, the first ray's length, density, roughness

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint index = id.y * bounce_width + id.x;
  const float up = Random(uint4(id.xy, frame, 4001u)) * 2.f - 1.f;
  const float turn = 6.2831853f * Random(uint4(id.xy, frame, 4002u));
  RayDesc ray;
  // The ball's middle, a micrometre beside it: driver 595.79 refuses the whole pipeline (E_OUTOFMEMORY, no message of the debug layer) where a
  // ray's origin or direction is a literal of zeros and its query is asked for both in the object's space, as the flat soldiers' cards do.
  ray.Origin = 1e-6f;
  ray.Direction = float3(sqrt(saturate(1.f - up * up)) * float2(cos(turn), sin(turn)), up);
  ray.TMin = 0.f;
  ray.TMax = 1e6f;
  TRACE_SURFACE(query, ray)
  reader_rays[index] = 0.f;
  if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return;
  const SurfacePoint wall = HitSurfacePoint(0u, query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(), query.CommittedObjectToWorld3x4(), ray.Direction);
  const float3 direction = CosineDirection(wall.face_normal, Random(uint4(id.xy, frame, 4003u)), Random(uint4(id.xy, frame, 4004u)));
  float density = dot(wall.face_normal, direction) / 3.14159265f;
  float roughness = 1.f;
  if (reader_lobes != 0u) {
    density = exp2(16.f * Random(uint4(id.xy, frame, 4005u)) - 4.f);
    roughness = Random(uint4(id.xy, frame, 4006u));
  }
  path_start = ScreenCone(query.CommittedRayT(), density, roughness);
#if defined(PATH_ROULETTE)
  const bool bounce = true;
  roulette_runs = true;
  roulette_colour = reader_colour;
#else
  const bool bounce = false;
#endif
  float first_distance;
  float3 first_normal;
  const float3 light_there = PathRadiance(LeavingOrigin(wall.position, wall.face_normal, wall.error_scale), direction, 1e4f, 0.f, 1.f, id.xy, 0u, bounce, first_distance, first_normal);
  reader_sums[index] += float4(light_there, 1.f);
  reader_rays[index] = float4(light_there.x, first_distance, density, roughness);
}
