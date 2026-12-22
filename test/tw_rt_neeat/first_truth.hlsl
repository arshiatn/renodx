/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What rt_neeat_first.hlsl's mean must be: every torch the pixel's tile lists, each with its own ray to its centre (the
// test's torches have no size), into the same textures.
#include "../../src/games/twattila/dlaa_helper/rt_neeat_first.hlsl"

[numthreads(8, 8, 1)]
void Truth(uint3 id : SV_DispatchThreadID) {
  SceneRayFlags();
  if (id.x >= width || id.y >= height) return;
  NeeatFirstSurface first;
  first.surface = RAB_GetGBufferSurface(int2(id.xy), false);
  const float4 position = float4(first.surface.position, first.surface.depth);
  const float3 normal = SurfaceNormal(int2(id.xy), position);
  const float3 origin = StartPast(RayOrigin(position, normal, Planar(int2(id.xy), position, normal)), position);
  float3 light = 0.f;
  for (uint torch = 0u; torch < light_count; ++torch) light += first.LightAt(torch) * (DiVisible(origin, lights[torch].xyz) ? 1.f : 0.f);
  DiStore(id.xy, first.surface.texel.w & 0xFFu, light);
}

// LightPoint's points: 64 x 64 even pairs of random numbers from the middle of the floor toward a torch of light_size.
RWStructuredBuffer<float4> light_points : register(u2, space2);
[numthreads(8, 8, 1)]
void Points(uint3 id : SV_DispatchThreadID) {
  light_points[id.y * 64u + id.x] = float4(LightPoint(float3(1.f, 0.f, 2.f), lights[0].xyz, light_size, (float2(id.xy) + 0.5f) / 64.f), 0.f);
}
