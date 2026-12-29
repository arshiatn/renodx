/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Whether the camera's ray meets a triangle of its own from the side that is drawn (sides.cpp).
RaytracingAccelerationStructure drawn : register(t0);
StructuredBuffer<float3> middles : register(t1);
RWStructuredBuffer<uint> met : register(u0);
cbuffer Eye : register(b0) {
  float3 eye;
  uint count;
};

[numthreads(64, 1, 1)]
void main(uint id : SV_DispatchThreadID) {
  if (id >= count) return;
  RayDesc ray;
  ray.Origin = eye;
  ray.Direction = middles[id] - eye;
  ray.TMin = 0.f;
  ray.TMax = 2.f;
  RayQuery<RAY_FLAG_NONE> query;
  query.TraceRayInline(drawn, RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_CULL_BACK_FACING_TRIANGLES, 0xFF, ray);
  uint meetings = 0u;
  while (query.Proceed()) {
    if (query.CandidatePrimitiveIndex() == id) ++meetings;
  }
  met[id] = meetings;
}
