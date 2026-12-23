/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Path-Traced Torch Light's shading (PT DI step 4c): each DI pixel's light from its shading reservoir, the game's light
// of the picked light (rt_di_surface.hlsli DiLight) times RTXDI's weight times a final ray to the pick's point of the
// light, into the addon's two DI textures (DiStore); every other render pixel 0 there (an exact pixel's light stays the
// game's, by its bits). NVIDIA's RTXDI-Library 3.2 (NVIDIA RTX SDKs License; rt_rtxdi_bridge.hlsli). This software
// contains source code provided by NVIDIA Corporation.
// DI_PAIR (R-2412, NVIDIA's NRD cleans the torches with the paths): the light in two parts without the material's colours
// into the denoiser's own two inputs, raw, with the metres to the picked point; rt_nrd_front.hlsl NRD_FRONT_PAIR packs them
// [NV: RTXDI FullSample ShadeSamples.hlsl:53-88, ShadingHelpers.hlsli:54-122 (ShadeSurfaceWithLightSample)].
// Build (build.ps1, RTXDI builds): dxc -T cs_6_5 -D PATH_DI -D PATH_REGIR -I <RTXDI>\Include -Fh rt_di_shade.h
// -Vn RT_DI_SHADE; with -T cs_6_9 -D OPACITY_MICROMAPS -Vn RT_DI_SHADE_OMM; both with -D DI_PAIR: RT_DI_SHADE_PAIR.
#define TW_POINT_LIGHT_PARTS
#define SMOKE_READ  // this pass's rays may meet the smoke: never beside LAST_SCENE_PASS
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_light_tiles.hlsli"
#include "./rt_di_surface.hlsli"
#include "./rt_rtxdi_bridge.hlsli"

#if defined(DI_PAIR)
RWTexture2D<float4> pair_diffuse : register(u120);   // the matte light, metres to the light's picked point (0: no light)
RWTexture2D<float4> pair_specular : register(u121);  // the shine over its colour, the same metres
#else
// The pixel's DI light into the addon's textures, the one place they are written (DI_PAIR leaves this
// function out): slm, skinlm: the game's two light models, the other 0; no ambient occlusion on either (R-2412).
// ours: the one writer of the addon's two DI textures, the pixel's light by its model.
void DiStore(uint2 pixel, uint model, float3 light) {
  const float3 kept = DiKept(light);
  // rt_di_store.hlsli DiRounded's sums, both textures' from one binade (calls to it here give other bytes).
  const float3 binade = exp2(floor(log2(max(kept, exp2(-14.f)))));
  const float3 bits[2] = {(((di_flags & DI_LIGHT_R11G11B10) != 0u) ? float3(6.f, 6.f, 5.f) : 10.f),
                          (((di_flags & (DI_LIGHT_R11G11B10 << 1)) != 0u) ? float3(6.f, 6.f, 5.f) : 10.f)};
  di_light[0][pixel] = float4((model == TW_POINT_LIGHT_SLM) ? kept + 0.5f * binade * exp2(-bits[0]) : 0.f, 0.f);
  di_light[1][pixel] = float4((model == TW_POINT_LIGHT_SKIN) ? kept + 0.5f * binade * exp2(-bits[1]) : 0.f, 0.f);
}
#endif

// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/DI/ShadeSamples.hlsl:33 the shading pass: the
// reservoir's light times its weight, behind a final visibility ray.
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  SceneRayFlags();
  if (id.x >= width || id.y >= height) return;
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(id.xy), false);
#if defined(DI_PAIR)
  float4 matte = 0.f, shine = 0.f;
#else
  float3 light = 0.f;
#endif
  if (RAB_IsSurfaceValid(surface)) {
    const RTXDI_DIReservoir reservoir = RTXDI_LoadDIReservoir(DiReservoirParameters(), id.xy, DI_SHADE_ARRAY);
    if (RTXDI_IsValidDIReservoir(reservoir)) {
      const RAB_LightInfo picked = RAB_LoadLightInfo(RTXDI_GetDIReservoirLightIndex(reservoir), false);
      const RAB_LightSample light_sample = RAB_SamplePolymorphicLight(picked, surface, RTXDI_GetDIReservoirSampleUV(reservoir));
      const float weight = RTXDI_GetDIReservoirInvPdf(reservoir);
      if (light_sample.light != RTXDI_InvalidLightIndex && weight > 0.f && RAB_GetConservativeVisibility(surface, light_sample)) {
#if defined(DI_PAIR)
        const DiLocalLight torch = DiLightOf(light_sample.light, false);
        DiLight(surface.texel, surface.position, torch, light_sample.position, matte.rgb, shine.rgb);
        if (torch.real) {
          // Each lobe as the picture gets it, the material's colour in it, is cut to TORCH_SAMPLE_MOST [NV: dxvk-remix
          // integrator_direct.slangh:556-559].
          matte.rgb *= TorchSampleShare(matte.rgb * TwPointLightMatteColour(DiLightSurface(surface.texel, surface.position)) * weight);
          shine.rgb *= TorchSampleShare(shine.rgb * weight);
        }
        const float light_distance = distance(surface.position, light_sample.position);
        matte = float4(DiKept(matte.rgb * weight), light_distance);
        shine = float4(DiKept(shine.rgb * weight / TwPointLightShineColour(DiLightSurface(surface.texel, surface.position))), light_distance);
#else
        const DiLocalLight torch = DiLightOf(light_sample.light, false);
        if (torch.real) {
          // Each lobe is cut alone [NV: dxvk-remix integrator_direct.slangh:556-559].
          float3 matte, shine;
          DiLight(surface.texel, surface.position, torch, light_sample.position, matte, shine);
          light = TorchSampleKept(matte * TwPointLightMatteColour(DiLightSurface(surface.texel, surface.position)) * weight) + TorchSampleKept(shine * weight);
        } else {
          light = DiLight(surface.texel, surface.position, torch, light_sample.position) * weight;
        }
#endif
      }
    }
  }
#if defined(DI_PAIR)
  pair_diffuse[id.xy] = matte;
  pair_specular[id.xy] = shine;
#else
  DiStore(id.xy, surface.texel.w & 0xFFu, light);
#endif
}
