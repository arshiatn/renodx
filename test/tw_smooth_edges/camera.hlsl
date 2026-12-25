/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The picture of tests.cpp: what the game's draws would hand the helper at each pixel of a camera at 0 that looks along +z, and the light the round
// thing itself would have there. None of the helper's functions: the corners' normals are decoded here a second time.
RaytracingAccelerationStructure scene : register(t0);
ByteAddressBuffer position_pool : register(t1);
struct Corners {
  uint4 words[6];
};
StructuredBuffer<Corners> hit_corners : register(t2);
cbuffer View : register(b0) {
  uint2 size;
  float spacing;  // metres a pixel, `away` metres before the eye
  float away;
  float4 light;  // w 0: the way toward the sun; else a torch's place
};
RWTexture2D<float4> positions : register(u0);
RWTexture2D<uint> geo_normals : register(u1);
RWTexture2D<uint4> light_surface : register(u2);
RWTexture2D<float4> truth : register(u3);  // the round thing's n.L, the triangle's, 0, 1 on the thing

// test\tw_drawn_normal.hpp DrawnNormal, a solid's.
uint DrawnNormal(float3 n) {
  n /= abs(n.x) + abs(n.y) + abs(n.z);
  float2 octahedron = n.xy;
  if (n.z < 0.f) octahedron = (1.f - abs(n.yx)) * float2(n.x >= 0.f ? 1.f : -1.f, n.y >= 0.f ? 1.f : -1.f);
  const uint2 half = uint2(round(saturate(octahedron * 0.5f + 0.5f) * 65534.f));
  return half.x | (max(half.y & ~1u, (half.x == 0u) ? 2u : 0u) << 16);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= size)) return;
  RayDesc ray;
  ray.Origin = 0.f;
  ray.Direction = normalize(float3((float(id.x) + 0.5f - 0.5f * float(size.x)) * spacing, (0.5f * float(size.y) - float(id.y) - 0.5f) * spacing, away));
  ray.TMin = 0.f;
  ray.TMax = 1e5f;
  RayQuery<RAY_FLAG_FORCE_OPAQUE> query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, 0xFFu, ray);
  query.Proceed();
  if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) {
    positions[id.xy] = 0.f;
    geo_normals[id.xy] = 0u;
    light_surface[id.xy] = 0u;
    truth[id.xy] = 0.f;
    return;
  }
  const uint triangle_index = query.CommittedPrimitiveIndex();
  const float3x4 to_world = query.CommittedObjectToWorld3x4();
  const float2 barycentrics = query.CommittedTriangleBarycentrics();
  const float3 weights = float3(1.f - barycentrics.x - barycentrics.y, barycentrics);
  const Corners painted_corners = hit_corners[triangle_index];
  float3 corners[3];
  float3 painted = 0.f;
  [unroll]
  for (uint corner = 0u; corner < 3u; ++corner) {
    corners[corner] = asfloat(position_pool.Load3((triangle_index * 36u) + (corner * 12u)));
    const uint packed = painted_corners.words[(2u * corner) + 1u].y;
    painted += weights[corner] * normalize(float3(packed & 0xFFu, (packed >> 8) & 0xFFu, (packed >> 16) & 0xFFu) / 127.5f - 1.f);
  }
  painted = normalize(painted);
  const float3 place = mul(to_world, float4(corners[0] * weights.x + corners[1] * weights.y + corners[2] * weights.z, 1.f));
  float3 face = normalize(cross(corners[1] - corners[0], corners[2] - corners[0]));  // the scene only moves the thing
  if (dot(face, place) > 0.f) face = -face;
  const float3 toward = (light.w != 0.f) ? normalize(light.xyz - place) : light.xyz;
  positions[id.xy] = float4(place, length(place));
  geo_normals[id.xy] = DrawnNormal(face);
  const uint3 bytes = uint3(round((painted * 0.5f + 0.5f) * 255.f));
  light_surface[id.xy] = uint4(bytes.x | (bytes.y << 8) | (bytes.z << 16) | (128u << 24), 0x0AB4B4B4u, 0x00FFFFFFu, 1u);
  truth[id.xy] = float4(dot(painted, toward), dot(face, toward), 0.f, 1.f);
}
