/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp part 7: a hit's normals (HitNormal, HitSurfacePoint) under an instance's transform that turns, stretches (EVEN: one
// scale) and, for every third, mirrors: their angles in degrees to the normal of the corners in the world. ENCODE: the pool first,
// as rt_scene_data.hlsli writes it.
#include "./rt_scene.hlsli"

#if defined(ENCODE)
RWBuffer<uint> encoded_normals : register(u0, space7);
#else
RWStructuredBuffer<float2> angles : register(u0, space7);  // the pool's, the corners'; -1: too thin a triangle to judge

float Share(uint primitive, uint number) {
  return Random(uint4(primitive, number, 0u, 0u));
}

float Degrees(float3 normal, float3 truth) {
  return degrees(atan2(length(cross(normal, truth)), abs(dot(normal, truth))));
}
#endif

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= width) return;
  const float3 a = asfloat(position_pool.Load3(id.x * 36u));
  const float3 b = asfloat(position_pool.Load3(id.x * 36u + 12u));
  const float3 c = asfloat(position_pool.Load3(id.x * 36u + 24u));
  const float3 face = cross(b - a, c - a);
#if defined(ENCODE)
  encoded_normals[id.x] = OctahedralEncode(normalize(face));
#else
  if (dot(face, face) < 1e-3f) {
    angles[id.x] = -1.f;
    return;
  }
  const float4 q = normalize(float4(Share(id.x, 1u), Share(id.x, 2u), Share(id.x, 3u), Share(id.x, 4u)) - 0.5f);
  const float3x3 turn = {1.f - 2.f * (q.y * q.y + q.z * q.z), 2.f * (q.x * q.y - q.z * q.w), 2.f * (q.x * q.z + q.y * q.w),
                         2.f * (q.x * q.y + q.z * q.w), 1.f - 2.f * (q.x * q.x + q.z * q.z), 2.f * (q.y * q.z - q.x * q.w),
                         2.f * (q.x * q.z - q.y * q.w), 2.f * (q.y * q.z + q.x * q.w), 1.f - 2.f * (q.x * q.x + q.y * q.y)};
  float3 scale = 0.5f + 1.3f * float3(Share(id.x, 5u), Share(id.x, 6u), Share(id.x, 7u));
#if defined(EVEN)
  scale = scale.x;
#endif
  if (id.x % 3u == 0u) scale.x = -scale.x;
  const float3x3 placed = mul(turn, float3x3(scale.x, 0.f, 0.f, 0.f, scale.y, 0.f, 0.f, 0.f, scale.z));
  const float3x4 object_to_world = {float4(placed[0], 40.f), float4(placed[1], -3.f), float4(placed[2], 25.f)};
  const float3 truth = normalize(cross(mul(placed, b - a), mul(placed, c - a)));
  angles[id.x] = float2(Degrees(HitNormal(0u, id.x, -truth, object_to_world), truth),
                        Degrees(HitSurfacePoint(0u, id.x, 0.3f, object_to_world, -truth).face_normal, truth));
#endif
}
