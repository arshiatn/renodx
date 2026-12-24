/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's truth: 4,096 rays a pixel over the sun's disk, in 64 x 64 equal parts of it, against the solids (mask 1) and
// the flag (mask 2) apart: no light behind a solid, the flag's colour behind it alone, else all of it. They start where the
// helper's do, a quarter of a pixel up (rt_camera.hlsli PixelSunStart): from the ground itself this sun's shadows lie 0.19 pixel aside.
RaytracingAccelerationStructure scene : register(t0);
RWTexture2D<float4> expected : register(u0);
cbuffer Truth : register(b0) {
  float3 toward_sun;
  float cone;  // the tangent of the sun's angular radius
  float3 flag_light;
  float camera_height;
  uint2 corner;  // the picture's pixel at (0, 0) here
  uint2 size;
  float2 picture;
  float2 half_view;  // metres of ground from the picture's middle to its edges
};

static const uint SIDE = 64u;

uint Hash(uint value) {
  value = value * 747796405u + 2891336453u;
  value = ((value >> ((value >> 28u) + 4u)) ^ value) * 277803737u;
  return (value >> 22u) ^ value;
}

bool Meets(float3 origin, float3 direction, uint mask) {
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 1.0e-3f;
  ray.TMax = 1.0e4f;
  RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, mask, ray);
  query.Proceed();
  return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= size)) return;
  const float2 at = ((float2(corner + id.xy) + 0.5f) / picture * 2.f - 1.f) * half_view;
  const float3 ground = float3(at.x, 0.25f * 2.f * half_view.y / picture.y, -at.y);
  const float3 across = normalize(cross(float3(0.f, 0.f, 1.f), toward_sun));
  const float3 beside = cross(toward_sun, across);
  float3 light = 0.f;
  for (uint index = 0u; index < SIDE * SIDE; ++index) {
    const uint random = Hash(id.x + Hash(id.y + Hash(index)));
    const float2 u = (float2(index % SIDE, index / SIDE) + float2(random & 0xFFFFu, random >> 16u) / 65536.f) / float(SIDE);
    const float angle = u.y * 6.28318531f;
    const float3 direction = normalize(toward_sun + (across * cos(angle) + beside * sin(angle)) * (sqrt(u.x) * cone));
    if (!Meets(ground, direction, 1u)) light += Meets(ground, direction, 2u) ? flag_light : 1.f;
  }
  expected[id.xy] = float4(light / float(SIDE * SIDE), 1.f);
}
