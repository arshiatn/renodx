/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Path-Traced Torch Light with NVIDIA's adaptive light sampling (rt_neeat.hlsli) in place of rt_di_initial, _temporal,
// _spatial and _shade: each DI pixel's torches, a few candidates and one or two shadow rays, the light through DiStore into
// the same two textures. No reuse between pixels or frames [NV: RTXPT uses NEE-AT without ReSTIR DI at the first surface,
// SampleCommon\CommandLine.h:45-46]. This software contains source code provided by NVIDIA Corporation.
// Build: as rt_di_shade (-D PATH_DI -D PATH_REGIR, RTXDI's -I) and rt_neeat.hlsli's.
// DiStore lives in the shading pass's file, under its main: that name is set aside here.
#define main DiShadeMain
#include "./rt_di_shade.hlsl"
#undef main
#include "./rt_light_point.hlsli"
#include "./rt_neeat.hlsli"

struct NeeatFirstSurface {
  RAB_Surface surface;
  // A torch the pixel's tile does not list keeps the game's own unshadowed light, so it is not to be picked.
  float3 LightAt(uint light) {
    if (light >= 128u || SetBit(surface.members, light) == 0u) return 0.f;
    return DiLight(surface.texel, surface.position, light);
  }
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  SceneRayFlags();
  if (id.x >= width || id.y >= height) return;
  NeeatFirstSurface first;
  first.surface = RAB_GetGBufferSurface(int2(id.xy), false);
  float3 light = 0.f;
  if (RAB_IsSurfaceValid(first.surface)) {
    // Its rays start where rt_lights' do (rt_di_initial; no other pixel needs the place, so it is not stored).
    const float4 position = float4(first.surface.position, first.surface.depth);
    const float3 normal = SurfaceNormal(int2(id.xy), position);
    const float3 origin = StartPast(RayOrigin(position, normal, Planar(int2(id.xy), position, normal)), position);
    RTXDI_RandomSamplerState rng = RabSampler(uint4(id.xy, frame, DIM_DI_INITIAL));
    const LightSampler light_sampler = NeeatSampler(id.xy, true);
    [loop]
    for (uint ray = 0u; ray < neeat_rays; ++ray) {
      const NeeatPick pick = NeeatPickLight(light_sampler, first, neeat_candidates, rng);
      if (pick.light == NEEAT_INVALID_LIGHT_INDEX) continue;
      const float2 random = float2(NeeatRandom(rng), NeeatRandom(rng));
      if (!DiVisible(origin, LightPoint(origin, lights[pick.light].xyz, light_size, random))) continue;
      light += NeeatLight(light_sampler, pick, neeat_candidates, neeat_rays, 1.f, rng);
    }
  }
  DiStore(id.xy, first.surface.texel.w & 0xFFu, light);
}
