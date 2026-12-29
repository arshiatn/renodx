/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Path-Traced Torch Light with NVIDIA's adaptive light sampling (rt_neeat.hlsli) in place of rt_di_initial, _temporal,
// _spatial and _shade: each DI pixel's torches, a few candidates and one or two shadow rays, the light through DiStore into
// the same two textures. No reuse between pixels or frames [NV: RTXPT uses NEE-AT without ReSTIR DI at the first surface,
// SampleCommon\CommandLine.h:45-46]. This software contains source code provided by NVIDIA Corporation.
// Build: as rt_di_shade (-D PATH_DI -D PATH_REGIR, RTXDI's -I) and rt_neeat.hlsli's, its three pairs of picks. With LATE_SURFACE
// (rt_neeat_late): the same from the solid late surfaces (rt_late_torches.hlsli), its picks the request's. With DI_PARTS (rt_neeat_first_*_parts):
// the light by part, as rt_di_shade's build of that name.
// PATH_NEEAT: rt_camera.hlsli's constants for it. DiStore lives in the shading pass's file, under its main: that name is set aside here.
#define PATH_NEEAT
#define main DiShadeMain
#include "./rt_di_shade.hlsl"
#undef main
#include "./rt_light_point.hlsli"
#include "./rt_neeat.hlsli"
#if defined(LATE_SURFACE)
#include "./rt_late_torches.hlsli"
#endif

struct NeeatFirstSurface {
  RAB_Surface surface;
  // Without LIGHTS_ALL a torch the pixel's tile does not list keeps the game's own unshadowed light, so it is not to be
  // picked. [OURS OP-045: a pick of such a torch is thrown away; right on average.]
  float3 LightAt(uint light, float2 random, out float3 light_point, out float point_chance) {
    light_point = 0.f;
    point_chance = 1.f;
    if (light >= listed_lights) return 0.f;
    if ((lights_in_bounce & LIGHTS_ALL) == 0u && (light >= 128u || SetBit(surface.members, light) == 0u)) return 0.f;
    const DiLocalLight torch = DiLightOf(light, false);
    // The torch's sphere with and without Ray Reconstruction, NVIDIA's one form (rt_light_point.hlsli); RTXDI's passes
    // aim at the centre of one that is not real without it (rt_rtxdi_bridge.hlsli RAB_SamplePolymorphicLight).
    light_point = LightPoint(surface.position, torch.place.xyz, light_size, random, torch.real, point_chance);
#if defined(LATE_SURFACE) && !defined(CONTROL_LATE_BEHIND_ITSELF)
    // As RTXDI's target there (rt_rtxdi_bridge.hlsli RAB_GetLightSampleTargetPdfForSurface).
    if (dot(surface.plane, light_point - surface.position) <= 0.f) return 0.f;
#endif
    if (surface.face.plant && UnderTriangle(surface.face, light_point - surface.position)) {  // the matt light alone, as rt_di_shade's
      float3 matte, shine;
      DiLight(surface.texel, surface.position, torch, light_point, matte, shine);
      return matte * TwPointLightMatteColour(DiLightSurface(surface.texel, surface.position));
    }
    return DiLight(surface.texel, surface.position, torch, light_point);
  }
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
  SceneRayFlags();
  if (id.x >= width || id.y >= height) return;
  NeeatFirstSurface first;
#if defined(LATE_SURFACE)
  first.surface = LateTorchSurface(id.xy);
#else
  first.surface = RAB_GetGBufferSurface(int2(id.xy), false);
#endif
#if defined(DI_PARTS)
  float3 matte_light = 0.f, shine_light = 0.f;
#else
  float3 light = 0.f;
#endif
  if (RAB_IsSurfaceValid(first.surface)) {
#if defined(LATE_SURFACE)
    const uint picks = DIM_LATE_TORCHES;
#else
    // Its rays start where rt_lights' do (rt_di_initial; no other pixel needs the place, so it is not stored).
    const float4 position = float4(first.surface.position, first.surface.depth);
    const float3 normal = SurfaceNormal(int2(id.xy), position);
    const float4 start_place = StartPlace(position);
    first.surface.face = DrawnFaceAt(int2(id.xy), start_place);  // di_origin is not this pass's
    KnowSoldier(first.surface.face);
    TurnToFace(first.surface);
    if (any(first.surface.face.normal != 0.f)) {
      first.surface.origin = PastHidden(start_place);
      first.surface.face.lift = LiftOf(id.xy, false, first.surface.face, first.surface.origin - start_place.xyz);
    } else {
      first.surface.origin = StartPast(RayOrigin(start_place, normal, Planar(int2(id.xy), position, normal)), start_place);
    }
    const uint picks = DIM_DI_INITIAL;
#endif
    RTXDI_RandomSamplerState rng = RabSampler(uint4(id.xy, frame, picks));
    const LightSampler light_sampler = NeeatSampler(id.xy, true);
    const NeeatPath path = {float3(1.f, 1.f, 1.f), 1.f, 1.f};
#if defined(LATE_SURFACE)
    [loop]
#else
    [unroll]
#endif
    for (uint ray = 0u; ray < NEEAT_RAYS; ++ray) {
      NeeatPick pick = NeeatPickLight(light_sampler, first, rng);
      if (pick.light == NEEAT_INVALID_LIGHT_INDEX) continue;
      RAB_LightSample picked = RAB_EmptyLightSample();
      picked.light = pick.light;
      picked.position = pick.light_point;
      const float3 start = DiStart(first.surface, picked);
      if (!DiVisible(start, pick.light_point, DiFace(first.surface, picked))) continue;
#if defined(DI_PARTS)
      // The pick's light once more, by part; what reaches the pixel and the weight are the sum's.
      const DiLocalLight torch = DiLightOf(pick.light, false);
      const float reaching = TorchFogLeft(torch.real, pick.light_point, first.surface.position)
                             * TorchSmokeLeft(start, pick.light_point, uint4(id.xy, frame, DIM_SMOKE_TORCH + ray));
      pick.arriving *= reaching;
      const float weight = reaching * NeeatWeight(light_sampler, pick, path, rng);
      float3 matte, shine;
      DiLight(first.surface.texel, first.surface.position, torch, pick.light_point, matte, shine);
      if (first.surface.face.plant && UnderTriangle(first.surface.face, pick.light_point - first.surface.position)) shine = 0.f;  // as LightAt's
      matte_light += matte * weight;
      shine_light += shine * weight;
#else
      pick.arriving *= TorchFogLeft(DiLightOf(pick.light, false).real, pick.light_point, first.surface.position);
      pick.arriving *= TorchSmokeLeft(start, pick.light_point, uint4(id.xy, frame, DIM_SMOKE_TORCH + ray));
      light += pick.arriving * NeeatWeight(light_sampler, pick, path, rng);
#endif
    }
  }
#if defined(LATE_SURFACE)
  StoreLateTorches(id.xy, first.surface, light);
#elif defined(DI_PARTS)
  DiStoreParts(id.xy, matte_light, shine_light);
#else
  DiStore(id.xy, first.surface.texel.w & 0xFFu, light);
#endif
}
