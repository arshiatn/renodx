/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's rays against the strands' strips: Hits, what rt_hair_hit.hlsli says of each; Cover, how much of a view stays bare.
// RTXCR_GEOMETRY: NVIDIA's own round normal beside ours, from her library's folder (not in this repository).

#include "rt_hair_strands.h"

RaytracingAccelerationStructure scene : register(t0);
StructuredBuffer<uint> hair_pieces : register(t1);
StructuredBuffer<float4> hair_points : register(t2);
StructuredBuffer<uint2> hair_walk : register(t3);
StructuredBuffer<HairCorner> hair_corners : register(t4);
StructuredBuffer<HairMeshStart> hair_meshes : register(t5);

#include "rt_hair_hit.hlsli"
#ifdef RTXCR_GEOMETRY
#include <rtxcr/geometry.hlsli>
#endif

struct Ray {
  float3 start;
  float3 direction;
};
struct Met {
  uint strip_triangle;  // 0xFFFFFFFF: nothing
  uint mesh;
  float share;
  float radius;
  float3 place;
  float3 normal;
  float3 hers;
  float2 texture_places[2];
};
StructuredBuffer<Ray> rays : register(t6);
RWStructuredBuffer<Met> met : register(u0);
RWByteAddressBuffer bare : register(u1);

cbuffer Constants : register(b0) {
  uint ray_count;
  float reach;
  uint side;  // Cover: pixels of the square view
  float3 corner;
  float3 across;  // over the whole view
  float3 down;
  float3 forward;
};

[numthreads(64, 1, 1)]
void Hits(uint3 id : SV_DispatchThreadID) {
  if (id.x >= ray_count) return;
  const Ray ray = rays[id.x];
  RayDesc desc = {ray.start, 0.f, ray.direction, reach};
  RayQuery<RAY_FLAG_FORCE_OPAQUE> query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, 0xFFu, desc);
  query.Proceed();
  Met result = (Met)0;
  result.strip_triangle = 0xFFFFFFFFu;
  if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
    result.strip_triangle = query.CommittedPrimitiveIndex();
    const HairHit hit = HairPiece(result.strip_triangle, query.CommittedTriangleBarycentrics(), ray.start, ray.direction);
    result.mesh = hit.mesh;
    result.share = hit.share;
    result.radius = hit.radius;
    result.place = hit.place;
    result.normal = hit.normal;
    result.texture_places = hit.texture_places;
#ifdef RTXCR_GEOMETRY
    const float4 start = hair_points[(hit.strand * HAIR_POINTS) + hit.piece];
    const float4 end = hair_points[(hit.strand * HAIR_POINTS) + hit.piece + 1u];
    const float3 hers = AdjustGeometryNormalDOTS(ray.start, ray.direction, start.xyz, end.xyz, start.w * HAIR_STORED_RADIUS, end.w * HAIR_STORED_RADIUS);
    result.hers = (dot(hers, ray.direction) > 0.f) ? -hers : hers;
#endif
  }
  met[id.x] = result;
}

[numthreads(8, 8, 1)]
void Cover(uint3 id : SV_DispatchThreadID) {
  const float2 share = (float2(id.xy) + 0.5f) / float(side);
  RayDesc desc = {corner + (across * share.x) + (down * share.y), 0.f, forward, reach};
  RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, 0xFFu, desc);
  query.Proceed();
  if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) bare.InterlockedAdd(0u, 1u);
}
