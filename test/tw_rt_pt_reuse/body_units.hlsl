/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A bounce point kept as a triangle of its body (-D PT_BODY_POINTS), its functions on their own, one unit a build (bodies.hpp).
#define PT_LAST_NUMBERS  // as the temporal pass reads
#include "../../src/games/twattila/dlaa_helper/rt_rtxdi_pt_bridge.hlsli"
#include "Rtxdi/PT/HybridShift.hlsli"

cbuffer BodyUnits : register(b0, space9) {
  uint unit_bodies;    // placed ones, their numbers 0 up; as many compact clusters
  uint unit_triangles;  // a body's
  uint unit_fault;
  uint unit_count;
};
struct BodyCase {
  float3 receiver;  // from the map's origin
  uint body;
  uint face;
  uint barycentrics;
  uint back;
  uint arriving;
};
StructuredBuffer<BodyCase> body_cases : register(t200);
RWStructuredBuffer<uint> body_counts : register(u200);
RWStructuredBuffer<float4> body_rows : register(u201);

#if defined(BODY_HITS)
// S-1: a random hit's place and normal by BodyPlace and by HitSurfacePoint, as the paths take it (from the eye).
// [0] places apart, [1] normals apart, [2] judged, [3] the farthest in thousandths of what is allowed; [4] and [5]: [0] and [3] by the
// count of the roundings both calls have. An axis, u = 2^-24, E = |matrix| x the largest corner: the hit's place 8 u E + 3 u of the
// matrix's offset from the eye, that offset 1 u, the eye added again 1 u of the place; BodyPlace's 12 u E (4 of them the stored
// barycentrics') + 3 u of the offset; and half a step of the barycentrics along both edges. x 1.001 for the second order.
[numthreads(64, 1, 1)]
void main(uint thread : SV_DispatchThreadID) {
  RTXDI_RandomSamplerState random = RTXDI_InitRandomSampler(uint2(thread & 1023u, thread >> 10), 1u + unit_count, 7u);
  uint body = min(uint(RTXDI_GetNextRandom(random) * unit_bodies), unit_bodies - 1u);
  const bool cluster = RTXDI_GetNextRandom(random) < 0.5f;
  const uint face = min(uint(RTXDI_GetNextRandom(random) * unit_triangles), unit_triangles - 1u);
  const float root = sqrt(RTXDI_GetNextRandom(random));
  float2 barycentrics = float2(1.f - root, RTXDI_GetNextRandom(random) * root);
  if ((thread & 15u) == 0u) {
    body = 1u;
    barycentrics.y = min(0.4985f, 1.f - barycentrics.x);
  }
  const float3 direction = normalize(float3(RTXDI_GetNextRandom(random), RTXDI_GetNextRandom(random), RTXDI_GetNextRandom(random)) - 0.5f);
  float3x4 to_world = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f};
  uint record = body_map.Load(BODY_MAP_FIRST_CLUSTER_RECORD) + body;
  if (!cluster) {
    to_world = float3x4(asfloat(scene_instances[1].Load4(body * 64u)), asfloat(scene_instances[1].Load4(body * 64u + 16u)), asfloat(scene_instances[1].Load4(body * 64u + 32u)));
    record = scene_instances[1].Load(body * 64u + 48u) & 0xFFFFFFu;
  }
  [unroll]
  for (uint axis = 0u; axis < 3u; ++axis) to_world[axis][3] -= eye[axis];
  const SurfacePoint met = HitSurfacePoint(record, face, barycentrics, to_world, direction);
  const uint3 hit = uint3(cluster ? BODY_CLUSTER | body : body, (unit_fault == 1u) ? (face + 1u) % unit_triangles : face, BodyBarycentrics(barycentrics));
  float3 position;
  float3 normal;
  float area;
  uint kept_record;
  const bool there = BodyPlace(hit, met.turned != (unit_fault == 2u), position, normal, area, kept_record);
  const uint at = (records[record].y + face) * 36u;
  const float3 v0 = asfloat(position_pool.Load3(at));
  const float3 v1 = asfloat(position_pool.Load3(at + 12u));
  const float3 v2 = asfloat(position_pool.Load3(at + 24u));
  const float longest = max(length(mul((float3x3)to_world, v1 - v0)), max(length(mul((float3x3)to_world, v2 - v1)), length(mul((float3x3)to_world, v0 - v2))));
  const float3 place = GlobalPlace(met.position);
  const float largest = max(abs(place.x), max(abs(place.y), abs(place.z)));
  const float allowed = longest / 65535.f + 8.f * (asfloat(asuint(largest) + 1u) - largest);
  const float apart = distance(position, place);
  InterlockedAdd(body_counts[0], (there && apart <= allowed) ? 0u : 1u);
  InterlockedAdd(body_counts[1], (there && all(abs(normal - met.face_normal) <= 1.0e-6f) && kept_record == record) ? 0u : 1u);
  InterlockedAdd(body_counts[2], 1u);
  const float3 offset = float3(to_world[0][3], to_world[1][3], to_world[2][3]);
  const float3 reach = mul(abs((float3x3)to_world), max(abs(v0), max(abs(v1), abs(v2))));
  const float3 edges = abs(mul((float3x3)to_world, v1 - v0)) + abs(mul((float3x3)to_world, v2 - v0));
  const float3 counted = 1.001f * (edges * (0.5f / 65535.f) + (20.f * reach + 4.f * abs(offset) + 3.f * abs(GlobalPlace(offset)) + abs(place)) / 16777216.f);
  const float3 parts = abs(position - place) / counted;
  const float worst = max(parts.x, max(parts.y, parts.z));
  InterlockedAdd(body_counts[4], (there && worst <= 1.f) ? 0u : 1u);
  InterlockedMax(body_counts[5], uint(min(worst, 1.0e6f) * 1000.f));
  InterlockedMax(body_counts[3], uint(min(apart / allowed, 1.0e6f) * 1000.f));
}
#elif defined(BODY_TABLE)
// The table's two answers for the numbers 0 up.
[numthreads(64, 1, 1)]
void main(uint thread : SV_DispatchThreadID) {
  if (thread >= unit_count) return;
  const uint number = ((thread & 1u) != 0u) ? BODY_CLUSTER | (thread >> 1) : thread >> 1;
  body_counts[thread * 2u] = BodyNow(number);
  body_counts[thread * 2u + 1u] = BodyLast(number);
}
#else
// A kept point over frames (S-6, S-7). BODY_FIRST: the first frame's new path. Else the next frame reads it as the temporal pass
// does, moves it to its receiver by the library's own factor and keeps it again. Rows, two a case: {the factor, rcWiPdf, whether a
// second reader of the same frame finds other bits, M}, {radiance, the decoded direction's x} and in the first frame's {direction, 0}.
[numthreads(64, 1, 1)]
void main(uint thread : SV_DispatchThreadID) {
  if (thread >= unit_count) return;
  const BodyCase one = body_cases[thread];
  const uint2 pixel = uint2(thread % bounce_width, thread / bounce_width);
  const RTXDI_ReservoirBufferParameters buffer = g_Const.restirPT.reservoirBuffer;
  const uint slot = g_Const.restirPT.bufferIndices.temporalResamplingInputBufferIndex;
#if defined(BODY_FIRST)
  float3 position;
  float3 normal;
  float area;
  uint record;
#if PT_BODY_POINTS == 3
  float error_scale;
  BodyPlace(uint3(one.body, one.face, one.barycentrics), 0u, one.back != 0u, position, normal, area, record, error_scale);
  pt_named_light = PT_SUN_LIGHT;
  pt_named_odds = 1.f;
#else
  BodyPlace(uint3(one.body, one.face, one.barycentrics), one.back != 0u, position, normal, area, record);
#endif
  pt_named_body = uint4(one.body, one.face, one.barycentrics, PT_BODY_MOVES | ((one.back != 0u) ? PT_BODY_BACK : 0u));
  RAB_Surface surface = RAB_EmptySurface();
  surface.normal = normal;
  pt_named_arriving = one.arriving;
  pt_named_share = RAB_SurfaceEvaluateBrdfPdf(surface, OctahedralDecode(one.arriving));
  const float3 way = one.receiver - position;
  const float inverse_term = dot(way, way) / saturate(dot(normal, normalize(way)));
  const RTXDI_PTReservoir made = RTXDI_MakePTReservoir(1.f, thread, 0u, 2u, 3u, inverse_term, 1.f, position, normal, float3(1.f, 2.f, 3.f), 1.f);
  RTXDI_StorePTReservoir(made, buffer, pixel, slot);
  body_rows[thread * 2u] = float4(1.f, pt_named_share, 0.f, made.M);
  body_rows[thread * 2u + 1u] = float4(OctahedralDecode(one.arriving), 0.f);
#else
  RTXDI_PTReservoir kept = RTXDI_LoadPTReservoir(buffer, pixel, slot);
  const RTXDI_PTReservoir again = RTXDI_UnpackPTReservoir(RTXDI_PackPTReservoir(kept));
#if PT_BODY_POINTS == 3
  const bool other_light = any(abs(again.radiance - kept.radiance) > 1.0e-6f * kept.radiance);  // kept without the point's share: one more product
#else
  const bool other_light = any(asuint(again.radiance) != asuint(kept.radiance));
#endif
  const bool other = other_light || again.arriving != kept.arriving || asuint(again.rcWiPdf) != asuint(kept.rcWiPdf);
  const float stored_term = kept.partialJacobian;
  float factor = CalculateJacobianWithCachedJacobian(one.receiver, kept);
#if defined(BODY_TERM_KEPT)
  kept.partialJacobian = stored_term;  // tests only
#endif
  if (unit_fault == 1u) factor = 1.f / factor;
  if (unit_fault == 2u) factor = 1.f;
  RTXDI_StorePTReservoir(kept, buffer, pixel, slot);
  body_rows[thread * 2u] = float4(factor, kept.rcWiPdf, other ? 1.f : 0.f, kept.M);
  body_rows[thread * 2u + 1u] = float4(kept.radiance, asfloat(kept.body.x));
#endif
}
#endif
