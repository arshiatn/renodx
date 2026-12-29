/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What rt_neeat_first.hlsl's mean must be: every torch the pixel's tile lists, its shadow the mean of 16 x 16 even rays to the
// points of its sphere that NVIDIA's own SphereLight::CalcSample gives (RTXPT, included, not copied), each with the light from
// that point; without a size one ray to its centre. Into the same textures. On cloth that light goes through by sheet_truth.hlsli, its rays to
// what stands behind it from there. TRUTH_MATT_ALONE: the lights' matt part alone, what a plant's
// triangle gets from behind [NV: dx12_forest scene\light_sampling.h:141-187].
#include "../../src/games/twattila/dlaa_helper/rt_neeat_first.hlsl"
#include "../tw_rt_di/sheet_truth.hlsli"

[numthreads(8, 8, 1)]
void Truth(uint3 id : SV_DispatchThreadID) {
  SceneRayFlags();
  if (id.x >= width || id.y >= height) return;
  NeeatFirstSurface first;
  first.surface = RAB_GetGBufferSurface(int2(id.xy), false);
  const float4 position = float4(first.surface.position, first.surface.depth);
  const float3 normal = SurfaceNormal(int2(id.xy), position);
  const float3 origin = StartPast(RayOrigin(position, normal, Planar(int2(id.xy), position, normal)), position);
  RTXDI_RandomSamplerState rng = RabSampler(uint4(id.xy, 12345u + frame, DIM_DI_INITIAL));
  const uint side = (light_size > 0.f) ? 16u : 1u;
  float3 light = 0.f;
  for (uint torch = 0u; torch < listed_lights; ++torch) {
    if ((lights_in_bounce & LIGHTS_ALL) == 0u && (torch >= 128u || SetBit(first.surface.members, torch) == 0u)) continue;
    const DiLocalLight lamp = DiLightOf(torch, false);
    const float3 to_lamp = lamp.place.xyz - first.surface.position;
    SphereLight sphere = (SphereLight)0;
    sphere.position = lamp.place.xyz;
    sphere.radius = lamp.real ? sqrt(TorchSeenRadiusSquared(dot(to_lamp, to_lamp), light_size)) : light_size;
    const float2 turn = float2(NeeatRandom(rng), NeeatRandom(rng));
    float3 seen = 0.f;
    for (uint ray = 0u; ray < side * side; ++ray) {
      const float2 random = (float2(ray % side, ray / side) + turn) / (float)side;
      const float3 aim = (light_size > 0.f) ? sphere.CalcSample(random, first.surface.position).Position : lamp.place.xyz;
      bool behind;
      float3 arriving = SheetLight(first.surface.texel, first.surface.position, lamp, aim, behind);
#if defined(TRUTH_MATT_ALONE)
      float3 matt;
      float3 shine;
      DiLight(first.surface.texel, first.surface.position, lamp, aim, matt, shine);
      arriving = matt * TwPointLightMatteColour(DiLightSurface(first.surface.texel, first.surface.position));
#endif
      if (any(arriving > 0.f) && DiVisible(behind ? position.xyz - normal * SurfaceOffset(position.w) : origin, aim, NO_DRAWN_FACE)) seen += arriving;
    }
    light += seen / (float)(side * side);
  }
  DiStore(id.xy, first.surface.texel.w & 0xFFu, light);
}

// LightPoint's points and their chance: 64 x 64 even pairs of random numbers from the middle of the floor toward a torch of light_size.
RWStructuredBuffer<float4> light_points : register(u4, space2);
[numthreads(8, 8, 1)]
void Points(uint3 id : SV_DispatchThreadID) {
  float chance;
  const float3 light_point = LightPoint(float3(1.f, 0.f, 2.f), ListedLightOf(0u, false).place.xyz, light_size, (float2(id.xy) + 0.5f) / 64.f, false, chance);
  light_points[id.y * 64u + id.x] = float4(light_point, chance);
}
