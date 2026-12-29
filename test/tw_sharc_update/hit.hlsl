/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp part h: what TRACE_SURFACE hands its caller (rt_scene.hlsli SurfaceHit) beside the same ray's query itself, every answer
// bit for bit.
#include "./rt_scene.hlsli"

RWStructuredBuffer<uint4> rays : register(u0, space7);  // met something, the answers that differ (a bit each), the hit's instance, its mesh

float Share(uint index, uint number) {
  return Random(uint4(index, number, 0u, 0u));
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= width) return;
  RayDesc ray;
  ray.Origin = 20.f * normalize(float3(Share(id.x, 1u), Share(id.x, 2u), Share(id.x, 3u)) - 0.5f);
  ray.Direction = normalize(16.f * (float3(Share(id.x, 4u), Share(id.x, 5u), Share(id.x, 6u)) - 0.5f) - ray.Origin);
  ray.TMin = 0.f;
  ray.TMax = 100.f;
  TRACE_SURFACE_TESTED(query, ray, PATH_RAYS_UNTIL_ROUND_2)
  TRACE_SURFACE(carried, ray)
  const bool met = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
  uint differs = (carried.CommittedStatus() != query.CommittedStatus()) ? 1u : 0u;
  if (met) {
    if (asuint(carried.CommittedRayT()) != asuint(query.CommittedRayT())) differs |= 2u;
    if (carried.CommittedInstanceID() != query.CommittedInstanceID()) differs |= 4u;
    if (carried.CommittedInstanceIndex() != query.CommittedInstanceIndex()) differs |= 8u;
    if (carried.CommittedGeometryIndex() != query.CommittedGeometryIndex()) differs |= 16u;
    if (carried.CommittedPrimitiveIndex() != query.CommittedPrimitiveIndex()) differs |= 32u;
    if (any(carried.CommittedObjectToWorld3x4() != query.CommittedObjectToWorld3x4())) differs |= 64u;
    if (any(carried.CommittedWorldToObject3x4() != query.CommittedWorldToObject3x4())) differs |= 128u;
    if (any(asuint(carried.CommittedTriangleBarycentrics()) != asuint(query.CommittedTriangleBarycentrics()))) differs |= 256u;
  }
  rays[id.x] = uint4(met ? 1u : 0u, differs, met ? query.CommittedInstanceIndex() : 0u, met ? query.CommittedGeometryIndex() : 0u);
}
