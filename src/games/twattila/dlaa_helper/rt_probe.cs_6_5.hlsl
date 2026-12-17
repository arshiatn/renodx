// The first-hit probe (RENODX_TW_PROBE, a test path for the harness's first-hit dump; rt_d3d12.hpp probe_*): each ray of
// the harness's list traced against the scene the request's trace used (the TLAS or the partitioned TLAS), every
// triangle taken as a hit (no alpha test): which instance a ray meets first and how far, not what it sees. Its DXR 1.2
// build (OPACITY_MICROMAPS: rt_probe_omm) on the micromapped TLAS: a query without RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS
// that meets a micromap is undefined (D3D12 Raytracing spec, "Opacity micromaps and TraceRayInline"); with it a
// micro-triangle known transparent is no hit, the rest of the triangle still is (X18).
#if !defined(PROBE_CONE_DUMP)
RaytracingAccelerationStructure scene : register(t0);  // PROBE_CONE_DUMP: rt_scene.hlsli's
#endif
// A ray and an answer are 32 bytes each (rt_d3d12.hpp PROBE_RAY_BYTES).
StructuredBuffer<float4> rays : register(t8);  // a ray: origin and TMax, then direction and instance mask (asfloat)
// A ray's answer: status (1: a triangle), InstanceID, InstanceIndex, InstanceContributionToHitGroupIndex; then asuint(T),
// GeometryIndex, PrimitiveIndex, front face.
// PROBE_FIRST_MASKED (R-1930 U10's lab variant, tests only through RENODX_TW_CONTROL_DEFINES; rt_d3d12.hpp
// PROBE_ANSWER_BYTES): the nearest non-opaque candidate in front of the nearest opaque triangle (the opaque ones commit by
// themselves; nothing is alpha-tested here: the CPU tells masked, unmasked and smoke records apart), eleven uint4 an
// answer: [0] flags (1: an opaque hit, 2: a candidate in front of it), the non-opaque candidates met, the candidate's
// InstanceID and GeometryIndex (its record, rt_scene.hlsli CANDIDATE_PASSES); [1] asuint(its t), its PrimitiveIndex, its
// InstanceIndex, asuint(the opaque hit's t); [2] - [4] its CandidateWorldToObject3x4 rows; [5] its barycentrics, the
// opaque hit's InstanceID and PrimitiveIndex; [6] its record's z (atlas slice | flags << 16) and w (cut-off), its UV words
// 0 and 1; [7] its UV word 2, the offset rays' steps (byte 0 the first's, byte 1 the second's; 0xFF: none met it), their
// t; [8] their barycentrics; [9], [10] their origins' offsets (xyz). The offset rays: the ray moved across itself by
// PROBE_OFFSET metres (then -1, 1/4, -1/4 of it) along two axes, opaque triangles culled, until one meets the same triangle
// (instance index, geometry, primitive): its barycentrics at two more points give the triangle's barycentric gradient in
// world space for every record kind (static, dynamic, compact clusters: no positions needed) [OURS: a test-only way to the
// UV Jacobian without a position pool; the CPU checks it on the static records against their recorded positions]. The
// mask word's bits 8 on are the query's ray flags (FORCE_OMM_2_STATE: Fast Leaf Shadows' cell, OPACITY_MICROMAPS builds
// only).
// PROBE_CONE_DUMP (with PROBE_FIRST_MASKED; R-1930 A1-4, tests only): a ray has a third float4, its cone at the origin
// (width, spread, 0, 0; d_r1930_1216.md 3.1), and the candidate also goes through the scene's own alpha test with it
// (rt_scene.hlsli CANDIDATE_PASSES' AlphaPasses, CONE_DUMP), four more uint4: [11] its cone_dump_lod, [12] its
// cone_dump_gradients (raw bits: a NaN stays a NaN; zeros when the record is not masked, [6]'s flags tell), [13] the
// triangle's normal word (normal_pool), the test's answer (1 passes), its Jacobian words 0 and 1 (jacobian_pool), [14]
// its Jacobian word 2, the ray's cone (asuint), the step (Settings cone_step). The answers file says "CD02". Under
// CONTROL_RAY_CONES_OFF (no cone, pool or step): two float4 a ray, 14 uint4 an answer, [13]'s words 0: "CD01".
RWStructuredBuffer<uint4> hits : register(u0, space1);
#if defined(PROBE_CONE_DUMP)
#define CONE_DUMP
#include "rt_scene.hlsli"
#endif
#if defined(PROBE_CONE_DUMP) && defined(RAY_CONES)
static const uint PROBE_RAY_FLOAT4 = 3u;
static const uint PROBE_ANSWER_UINT4 = 15u;
#elif defined(PROBE_CONE_DUMP)
static const uint PROBE_RAY_FLOAT4 = 2u;
static const uint PROBE_ANSWER_UINT4 = 14u;
#elif defined(PROBE_FIRST_MASKED)
Buffer<uint4> records : register(t3);  // rt_scene.hlsli's (the request's descriptor table, bound again for this dispatch)
Buffer<uint> uv_pool : register(t4);
static const uint PROBE_RAY_FLOAT4 = 2u;
static const uint PROBE_ANSWER_UINT4 = 11u;
#else
static const uint PROBE_RAY_FLOAT4 = 2u;
#endif
#if defined(PROBE_FIRST_MASKED)
static const float PROBE_OFFSET = 0.01f;  // metres: float32 positions near 1 km have 6e-5 m steps (0.6 % of it)
#endif
cbuffer Dispatch : register(b1) {
  uint ray_count;
};

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= ray_count) return;
  const float4 origin = rays[id.x * PROBE_RAY_FLOAT4];
  const float4 direction = rays[id.x * PROBE_RAY_FLOAT4 + 1u];
  RayDesc ray;
  ray.Origin = origin.xyz;
  ray.TMin = 0.f;
  ray.Direction = direction.xyz;
  ray.TMax = origin.w;
#if defined(OPACITY_MICROMAPS)
  RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES, RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS> query;
#else
  RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> query;
#endif
#if defined(PROBE_FIRST_MASKED)
  query.TraceRayInline(scene, asuint(direction.w) >> 8, asuint(direction.w) & 0xFFu, ray);
  uint met = 0u;
  float candidate_t = ray.TMax;
  uint4 candidate = uint4(0u, 0u, 0u, 0u);
  float3x4 world_to_object = (float3x4)0;
  float2 barycentrics = float2(0.f, 0.f);
  while (query.Proceed()) {
    if (query.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE) continue;
    ++met;
    if (query.CandidateTriangleRayT() < candidate_t) {
      candidate_t = query.CandidateTriangleRayT();
      candidate = uint4(query.CandidateInstanceID(), query.CandidateGeometryIndex(), query.CandidatePrimitiveIndex(), query.CandidateInstanceIndex());
      world_to_object = query.CandidateWorldToObject3x4();
      barycentrics = query.CandidateTriangleBarycentrics();
    }
  }
  const bool opaque = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
  const float opaque_t = opaque ? query.CommittedRayT() : -1.f;
  const bool in_front = met != 0u && (!opaque || candidate_t < opaque_t);
  uint4 record = uint4(0u, 0u, 0u, 0u);
  uint3 uvs = uint3(0u, 0u, 0u);
  uint steps_met = 0xFFFFu;
  float2 offset_t = float2(-1.f, -1.f);
  float4 offset_barycentrics = float4(0.f, 0.f, 0.f, 0.f);
  float3 offsets[2] = {float3(0.f, 0.f, 0.f), float3(0.f, 0.f, 0.f)};
  if (in_front) {
    record = records[candidate.x + candidate.y];
    const uint first = record.x + (candidate.z * 3u);
    uvs = uint3(uv_pool[first], uv_pool[first + 1u], uv_pool[first + 2u]);
    const float3 across = normalize(cross(direction.xyz, (abs(direction.y) < 0.9f) ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f)));
    const float3 axes[2] = {across, cross(direction.xyz, across)};
    const float steps[4] = {PROBE_OFFSET, -PROBE_OFFSET, 0.25f * PROBE_OFFSET, -0.25f * PROBE_OFFSET};
    for (uint axis = 0u; axis < 2u; ++axis) {
      uint step_met = 0xFFu;
      for (uint step = 0u; step < 4u && step_met == 0xFFu; ++step) {
        RayDesc moved = ray;
        moved.Origin = ray.Origin + (axes[axis] * steps[step]);
        moved.TMax = 3.0e38f;
#if defined(OPACITY_MICROMAPS)
        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES, RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS> moved_query;
#else
        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> moved_query;
#endif
        moved_query.TraceRayInline(scene, RAY_FLAG_CULL_OPAQUE | (asuint(direction.w) >> 8), asuint(direction.w) & 0xFFu, moved);
        while (moved_query.Proceed()) {
          if (moved_query.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE || moved_query.CandidateInstanceIndex() != candidate.w
              || moved_query.CandidateGeometryIndex() != candidate.y || moved_query.CandidatePrimitiveIndex() != candidate.z) {
            continue;
          }
          step_met = step;
          offset_t[axis] = moved_query.CandidateTriangleRayT();
          const float2 moved_barycentrics = moved_query.CandidateTriangleBarycentrics();
          offset_barycentrics[axis * 2u] = moved_barycentrics.x;
          offset_barycentrics[axis * 2u + 1u] = moved_barycentrics.y;
          offsets[axis] = moved.Origin - ray.Origin;
          moved_query.Abort();
        }
      }
      steps_met = (steps_met & ~(0xFFu << (axis * 8u))) | (step_met << (axis * 8u));
    }
  }
  const uint base = id.x * PROBE_ANSWER_UINT4;
  hits[base] = uint4((opaque ? 1u : 0u) | (in_front ? 2u : 0u), met, candidate.x, candidate.y);
  hits[base + 1u] = uint4(asuint(in_front ? candidate_t : -1.f), candidate.z, candidate.w, asuint(opaque_t));
  hits[base + 2u] = asuint(world_to_object[0]);
  hits[base + 3u] = asuint(world_to_object[1]);
  hits[base + 4u] = asuint(world_to_object[2]);
  hits[base + 5u] = uint4(asuint(barycentrics), opaque ? query.CommittedInstanceID() : 0u, opaque ? query.CommittedPrimitiveIndex() : 0u);
  hits[base + 6u] = uint4(record.z, record.w, uvs.x, uvs.y);
  hits[base + 7u] = uint4(uvs.z, steps_met, asuint(offset_t));
  hits[base + 8u] = asuint(offset_barycentrics);
  hits[base + 9u] = uint4(asuint(offsets[0]), 0u);
  hits[base + 10u] = uint4(asuint(offsets[1]), 0u);
#if defined(PROBE_CONE_DUMP)
#if defined(RAY_CONES)
  const float2 cone = rays[id.x * PROBE_RAY_FLOAT4 + 2u].xy;
#endif
  const bool passes = in_front
                      && AlphaPasses(candidate.x + candidate.y, candidate.z, barycentrics
                                     CONE_INPUTS(candidate_t, direction.xyz, (float3x3)world_to_object, cone));
  hits[base + 11u] = asuint(cone_dump_lod);
  hits[base + 12u] = asuint(cone_dump_gradients);
#if defined(RAY_CONES)
  const uint first = record.x + candidate.z * 3u;
  const uint3 jacobian = in_front ? uint3(jacobian_pool[first], jacobian_pool[first + 1u], jacobian_pool[first + 2u]) : 0u;
  hits[base + 13u] = uint4(in_front ? normal_pool[record.y + candidate.z] : 0u, passes ? 1u : 0u, jacobian.xy);
  hits[base + 14u] = uint4(jacobian.z, asuint(cone), cone_step);
#else
  hits[base + 13u] = uint4(in_front ? normal_pool[record.y + candidate.z] : 0u, passes ? 1u : 0u, 0u, 0u);
#endif
#endif
#else
  query.TraceRayInline(scene, RAY_FLAG_NONE, asuint(direction.w) & 0xFFu, ray);
  while (query.Proceed()) {
    if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) query.CommitNonOpaqueTriangleHit();
  }
  if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
    hits[id.x * 2u] = uint4(1u, query.CommittedInstanceID(), query.CommittedInstanceIndex(), query.CommittedInstanceContributionToHitGroupIndex());
    hits[id.x * 2u + 1u] = uint4(asuint(query.CommittedRayT()), query.CommittedGeometryIndex(), query.CommittedPrimitiveIndex(),
                                 query.CommittedTriangleFrontFace() ? 1u : 0u);
  } else {
    hits[id.x * 2u] = uint4(0u, 0u, 0u, 0u);
    hits[id.x * 2u + 1u] = uint4(asuint(-1.f), 0u, 0u, 0u);
  }
#endif
}
