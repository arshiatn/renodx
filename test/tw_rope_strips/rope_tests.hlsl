/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Rays of the helper's own loops at ropes (tests.cpp). RT_SCENE, RT_CAMERA: the helper's files, or copies with a fault.
#include RT_SCENE
#include RT_CAMERA

struct Way {
  float3 origin;  // Widths: a place on the rope's own line, in the structure's world. Starts: the place the picture gives, from the eye.
  float depth;    // Starts: its distance from the camera; else 0
  float3 direction;
  float reach;    // Widths: how far beside the line the first ray lies
  float3 across;  // Widths: the way from a ray to the next, of length 1. Starts: the normal
  float range;
};
struct Answer {
  float3 origin;
  uint occluded;  // bit 0: Occluded; 1: OccludedSolid; 2: TRACE_SURFACE_TESTED met something
  float3 position;
  uint record;    // of the nearest hit
  float3 normal;
  float ray_t;
};
StructuredBuffer<Way> ways : register(t0, space7);
RWStructuredBuffer<uint2> widths : register(u0, space7);  // of WIDTH_RAYS rays side by side: how many Occluded says are blocked, how many OccludedSolid
RWStructuredBuffer<Answer> answers : register(u1, space7);

static const uint WIDTH_RAYS = 1024u;

[numthreads(16, 1, 1)]
void Widths(uint number : SV_DispatchThreadID) {
  const Way way = ways[number];
  uint2 met = 0u;
  for (uint index = 0u; index < WIDTH_RAYS; ++index) {
    const float3 origin = way.origin + (way.across * (way.reach * (((index + 0.5f) * 2.f / WIDTH_RAYS) - 1.f))) - (way.direction * (0.5f * way.range));
    met.x += Occluded(origin, way.direction, way.range, SOLID_THINGS) ? 1u : 0u;
    met.y += OccludedSolid(origin, way.direction, way.range) ? 1u : 0u;
  }
  widths[number] = met;
}

[numthreads(64, 1, 1)]
void Rays(uint number : SV_DispatchThreadID) {
  const Way way = ways[number];
  Answer answer = (Answer)0;
  answer.origin = (way.depth != 0.f) ? PixelSunStart(float4(way.origin, way.depth), way.across, way.direction) : way.origin;
  answer.occluded = (Occluded(answer.origin, way.direction, way.range, SOLID_THINGS) ? 1u : 0u)
                    | (OccludedSolid(answer.origin, way.direction, way.range) ? 2u : 0u);
  RayDesc ray;
  ray.Origin = answer.origin;
  ray.Direction = way.direction;
  ray.TMin = 0.f;
  ray.TMax = way.range;
  TRACE_SURFACE_TESTED(query, ray, SOLID_THINGS)
  if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
    answer.occluded |= 4u;
    answer.record = query.CommittedInstanceID() + query.CommittedGeometryIndex();
    answer.ray_t = query.CommittedRayT();
    const SurfacePoint met = HitSurfacePoint(answer.record, query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(), query.CommittedObjectToWorld3x4(), way.direction);
    answer.position = met.position;
    answer.normal = met.face_normal;
  }
  answers[number] = answer;
}
