/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's rays: ray i starts in front of one micro-triangle of its own triangle; every candidate is taken. An answer: the
// triangle met, counted through all clusters, + 1 (0: none), and how many candidates came to the shader (a micromap's known states
// bring none).
// Opacity micromaps as rt_scene.hlsli's SCENE_QUERY has them (OPACITY_MICROMAPS: shader model 6.9); without: the pipeline's flag.
RaytracingAccelerationStructure scene : register(t0);
StructuredBuffer<float3> origins : register(t1);
RWStructuredBuffer<uint2> answers : register(u0);
cbuffer Rays : register(b0) {
  uint ray_count;
  uint ray_flags;  // RAY_FLAG_FORCE_OMM_2_STATE (0x400) or 0: a runtime value, as rt_scene.hlsli's scene_ray_flags
  uint cluster_triangles;
};

[numthreads(64, 1, 1)]
void main(uint3 id: SV_DispatchThreadID) {
  if (id.x >= ray_count) return;
  RayDesc ray;
  ray.Origin = origins[id.x];
  ray.Direction = float3(0.f, 0.f, 1.f);
  ray.TMin = 0.f;
  ray.TMax = 10.f + OPTION;  // other bytes for each NVAPI state: no cached pipeline of another one can answer
#if defined(OPACITY_MICROMAPS)
  RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES, RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS> query;
#else
  RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> query;
#endif
  query.TraceRayInline(scene, ray_flags, 0xFFu, ray);
  uint candidates = 0u;
  while (query.Proceed()) {
    if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) {
      ++candidates;
      query.CommitNonOpaqueTriangleHit();
    }
  }
  const bool hit = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
  answers[id.x] = uint2(hit ? (query.CommittedGeometryIndex() * cluster_triangles + query.CommittedPrimitiveIndex() + 1u) : 0u, candidates);
}
