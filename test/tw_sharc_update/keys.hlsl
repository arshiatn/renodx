/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp part 3: the cache's key of one surface point met by two rays, the update's and a reader's, by the functions both
// use (HitSurfacePoint, MakeSharcHit). WRONG_NORMAL: one of them by a G-buffer's kind of normal, up to 40 degrees off. OTHER_SIDE: the
// reader's ray comes from the triangle's other side. FLAGS_LOST: the update hands over no record flags.
#include "./rt_path.hlsli"

RWStructuredBuffer<uint> key_counts : register(u0, space7);  // pairs, equal pairs, readers' keys by their triangle's own normal

uint64_t KeyBy(uint primitive, float3 at, float3 origin, bool wrong, uint record_flags, out uint64_t plain) {
  const float3 a = asfloat(position_pool.Load3(primitive * 36u));
  const float3 b = asfloat(position_pool.Load3(primitive * 36u + 12u));
  const float3 c = asfloat(position_pool.Load3(primitive * 36u + 24u));
  // The ray's own barycentrics (Moeller and Trumbore 1997).
  const float3 direction = normalize(at - origin);
  const float3 p = cross(direction, c - a);
  const float scale = 1.f / dot(b - a, p);
  const float3 s = origin - a;
  const float2 barycentrics = float2(dot(s, p), dot(direction, cross(s, b - a))) * scale;
  const float3x4 same = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f};
  const SurfacePoint surface_point = HitSurfacePoint(0u, primitive, barycentrics, same, direction);
  float3 normal = surface_point.face_normal;
  if (wrong) normal = normalize(normal + 0.7f * (float3(Random(uint4(primitive, 1u, 0u, 0u)), Random(uint4(primitive, 2u, 0u, 0u)), Random(uint4(primitive, 3u, 0u, 0u))) * 2.f - 1.f));
  const SharcHitData hit = MakeSharcHit(surface_point.position, normal, record_flags, 0.f, 1.f);
  plain = HashGridComputeSpatialHash(GlobalPlace(surface_point.position), normal, Sharc().hashGridParameters);
  return HashGridComputeSpatialHash(hit.positionWorld, hit.normalWorld, Sharc().hashGridParameters);
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= width) return;
  const float3 a = asfloat(position_pool.Load3(id.x * 36u));
  const float3 b = asfloat(position_pool.Load3(id.x * 36u + 12u));
  const float3 c = asfloat(position_pool.Load3(id.x * 36u + 24u));
  const float2 u = float2(Random(uint4(id.x, 4u, 0u, 0u)), Random(uint4(id.x, 5u, 0u, 0u)));
  const float2 share = (u.x + u.y > 1.f) ? 1.f - u : u;
  const float3 at = a + (b - a) * share.x + (c - a) * share.y;
  const float3 face = cross(b - a, c - a);
  if (dot(face, face) < 1e-12f) return;
  const float3 normal = normalize(face);
  const float3 from_update = at + CosineDirection(normal, Random(uint4(id.x, 6u, 0u, 0u)), Random(uint4(id.x, 7u, 0u, 0u))) * (1.f + 30.f * Random(uint4(id.x, 8u, 0u, 0u)));
#if defined(OTHER_SIDE)
  const float3 reader_side = -normal;
#else
  const float3 reader_side = normal;
#endif
  const float3 from_reader = at + CosineDirection(reader_side, Random(uint4(id.x, 9u, 0u, 0u)), Random(uint4(id.x, 10u, 0u, 0u))) * (1.f + 30.f * Random(uint4(id.x, 11u, 0u, 0u)));
#if defined(WRONG_NORMAL)
  const bool wrong = true;
#else
  const bool wrong = false;
#endif
  InterlockedAdd(key_counts[0], 1u);
  const uint record_flags = records[0].z >> 16;
#if defined(FLAGS_LOST)
  const uint update_flags = 0u;
#else
  const uint update_flags = record_flags;
#endif
  uint64_t plain;
  const uint64_t stored = KeyBy(id.x, at, from_update, wrong, update_flags, plain);
  const uint64_t asked = KeyBy(id.x, at, from_reader, false, record_flags, plain);
  if (stored == asked) InterlockedAdd(key_counts[1], 1u);
  if (asked == plain) InterlockedAdd(key_counts[2], 1u);
}
