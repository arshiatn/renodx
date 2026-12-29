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
// [NV: RTXDI FullSample ShadeSamples.hlsl:53-88, ShadingHelpers.hlsli:54-122 (ShadeSurfaceWithLightSample)]. And how bright each part
// is, for NRD's history confidence (rt_di_gradient.hlsl).
// DI_PARTS (R-3372, dlaa_bridge.h RT_DI_PARTS): the finished light in the same two parts for the addon, in place of the one sum: the matte light
// without the material's colour, the shine with its own [NV: RTX Remix a437ee8 composite_alpha_blend.comp.slang:52-70, what a see-through thing
// takes from the ground; RTXDI FullSample ShadeSamples.hlsl:53-88, the matte light without the colour from the start].
// With the sun in the memory (DI_SUN) its share of each pixel into sun_share, for the game's own sun draw: K = the exact ray of
// the picked point of its disk times RTXDI's weight, a ratio estimator [Heitz, Hill, McGuire, "Combining Analytic Direct
// Illumination and Stochastic Shadows", I3D 2018 (NVIDIA Research); NV: NRD README.md, shadows of many lights: sum(L x S) /
// sum(L)]. The two together are the pixel's one pick, so K is 0 where a torch was
// kept, and above 1 where the sun was.
// Build (build.ps1, RTXDI builds): dxc -T cs_6_5 -D PATH_DI -D PATH_REGIR -I <RTXDI>\Include -Fh rt_di_shade.h
// -Vn RT_DI_SHADE; with -T cs_6_9 -D OPACITY_MICROMAPS -Vn RT_DI_SHADE_OMM; both with -D DI_PAIR: RT_DI_SHADE_PAIR, with -D DI_PARTS:
// RT_DI_SHADE_PARTS.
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
RWTexture2D<float2> torch_luminance[2] : register(u170);  // DiPairLight's brightness, 0 without light: this trace's at DiParity()
#else
// x K, the game's sun light's factor in place of its shadow; y V, how much of the sun arrives (sky: both 1).
RWTexture2D<float2> sun_share : register(u128);
// K's colour with Coloured Shadows, 1 - the filter as rt_sun.hlsli `tint` has it [NV: NRD NRD.hlsli:1015
// SIGMA_FrontEnd_PackTranslucency, a sun shadow with its colour] [OURS OP-233: a texture of its own: a share above 1 does not fit
// theirs, and `tint` is the trace's ray's, which went to another point of the disk].
RWTexture2D<unorm float4> sun_share_tint : register(u132);

// The sun's share of a pixel. `kept`: the memory's pick, `weight` its own, 0: a torch's or none.
void StoreSun(uint2 pixel, RAB_Surface surface, RAB_LightSample kept, float weight) {
  const float4 position = positions[pixel];
  float2 share = 1.f;
  float3 colour = 1.f;
  if (position.w > 0.f) {
    const bool in_memory = RAB_IsSurfaceValid(surface);
    // Nothing of the sun here: V is the trace's own ray's, for the shaders that read it beside K.
    share = float2(0.f, visibility[pixel]);
    if (!in_memory || (kept.light == SUN_LIGHT && weight > 0.f)) {
      const SunPixel seen_from = SunPixelAt(int2(pixel), position, grass_shadow_range <= 0.f || position.w <= grass_shadow_range);
      float3 direction = kept.direction;
      float3 start = LightRayStart(surface.sun_origin, surface.face, direction);
      float t_min = RayBegin(surface.face, SHADE_RAY_OFFSET);
      if (!in_memory) {
        // A surface without a memory (no light model, no normal, no HDR state yet) takes its own pick and one exact ray: the
        // game's sun draw lights it too [NV: RTX Remix shaders\rtx\algorithm\integrator_direct.slangh:501-520].
        direction = SunLightPoint(sun[uint2(0, 0)].xyz, float2(Random(uint4(pixel, frame, DIM_SUN_DISK)), Random(uint4(pixel, frame, DIM_SUN_DISK + 1u))));
        start = PixelSunStart(int2(pixel), seen_from.position, seen_from.normal, direction, t_min);
      }
      float smoke;
      const float seen = SunSeen(seen_from, start, direction, colour, smoke, t_min);
      share = float2(in_memory ? min(seen * weight, 65504.f) : seen, seen);
    }
  }
  sun_share[pixel] = DiRounded(float3(share, 0.f), false).xy;
  // a: as rt_sun_pixel.hlsli's `tint`.
  if ((path_flags & PATH_TINT) != 0u) sun_share_tint[pixel] = float4(1.f - colour, ((di_flags & DI_SUN_SHEETS) != 0u) ? LightSurfaceThrough(light_surface[pixel]) : 0.f);
}

// The sky's light arriving at a pixel (di_sky). `kept`, `weight`: as StoreSun's; a torch or the sun kept: 0. The exact ray is the module's own
// first one, from its start (DiSkyStart), asked in its order (rt_rtxdi_pt_bridge.hlsli: grass near the start, then the surfaces).
void StoreSky(uint2 pixel, RAB_Surface surface, RAB_LightSample kept, float weight) {
  float3 start = DiStartToward(surface, kept.direction, true);
  float3 direction = kept.direction;
  float3 arriving = 0.f;
  if (RAB_IsSurfaceValid(surface)) {
    if (kept.light == SKY_LIGHT && weight > 0.f) arriving = SkyArriving(surface, direction) / kept.solid_angle_pdf * weight;
  } else if (positions[pixel].w > 0.f) {
    // A surface without a memory takes one ray of its own, as it does for the sun (StoreSun).
    const float4 position = positions[pixel];
    // The G-buffer's normal as the paths' guide has it, whatever the light model; the depth's only where none is drawn.
    const uint drawn = light_surface[pixel].x;
    const float3 drawn_normal = float3(drawn & 0xFFu, (drawn >> 8u) & 0xFFu, (drawn >> 16u) & 0xFFu) * (2.f / 255.f) - 1.f;
    float3 normal = ((drawn & 0xFFFFFFu) != 0u && dot(drawn_normal, drawn_normal) > 9.99895e-7f) ? normalize(drawn_normal) : SurfaceNormal(int2(pixel), position);
    const float4 start_place = StartPlace(position);
    surface.face = DrawnFaceAt(int2(pixel), start_place);
    if (any(surface.face.normal != 0.f)) {
      if (!surface.face.plant) normal = NrdNormal(normal, surface.face.normal, sun[uint2(1, 0)].xyz - position.xyz);  // one sheet seen from behind, as TurnToFace
      surface.sky_origin = PastHidden(start_place);
    } else {
      surface.sky_origin = DiSkyStart(position.xyz, normal, DiSkyStep(pixel, position, start_place, normal), sun[uint2(1, 0)].xyz, start_place.xyz);
    }
    surface.position = position.xyz;
    surface.normal = normal;
    surface.transmittance = LightSurfaceThrough(light_surface[pixel]);
    // From behind a sheet as often as its share, as the paths' bounce there in the same frame (rt_rtxdi_pt_bridge.hlsli RAB_GetGBufferSurface).
    if (Random(uint4(pixel, frame, DIM_DI_INITIAL + 6u)) < surface.transmittance) normal = -normal;
    direction = CosineDirection(normal, Random(uint4(pixel, frame, DIM_DI_INITIAL + 4u)), Random(uint4(pixel, frame, DIM_DI_INITIAL + 5u)));
    start = DiStartToward(surface, direction, true);
    arriving = SkyLight(direction, KeptShade(), 0.f) * SkyCalibration(normal);
  }
  DrawnFace face = FaceToward(surface.face, surface.normal, direction, surface.transmittance);
  start = RayStart(start, face, direction);
  const float t_min = RayBegin(face, PATH_RAY_TMIN);
  if (any(arriving > 0.f)) KnowSoldier(face);
  start_card = face.soldier - 1u;
  if (any(arriving > 0.f)
      && (UnderFace(face, direction) || !FirstSkyOpen(start, direction, sky_range, t_min) || SURFACE_OCCLUDED_FROM(start, direction, t_min, sky_range))) {
    arriving = 0.f;
  }
  start_card = NO_CARD;
  // The smoke on the final ray's way, as on a torch's (TorchSmokeLeft, its number is free here: one pick a pixel), to the paths' own end of the sky
  // and seen from where theirs is (rt_path.hlsli SMOKE_SKY_WAY, SmokeLeft): in the frames in which the paths bring this sky they dim it by the same
  // smoke (rt_pt_final.hlsl) [NV: RTXDI fdbd9b3 ShadingHelpers.hlsli:80-96, RAB_VisibilityTest.hlsli:82-139].
  if (any(arriving > 0.f) && (di_flags & DI_SMOKE) != 0u) {
    arriving *= SmokeAlong(start, direction, 1.0e4f * 1.001f, start - direction * distance(start, sun[uint2(1, 0)].xyz), SMOKE_FAINT, Random(uint4(pixel, frame, DIM_SMOKE_TORCH)));
  }
  di_sky[pixel] = float4(DiRounded(DiKept(arriving), false), 0.f);
}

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
#if defined(DI_PARTS)
// The same two textures by part, both models in each: matte x TwPointLightMatteColour + shine is DiStore's light.
void DiStoreParts(uint2 pixel, float3 matte, float3 shine) {
  di_light[0][pixel] = float4(DiRounded(DiKept(matte), (di_flags & DI_LIGHT_R11G11B10) != 0u), 0.f);
  di_light[1][pixel] = float4(DiRounded(DiKept(shine), (di_flags & (DI_LIGHT_R11G11B10 << 1)) != 0u), 0.f);
}
#endif
#endif

// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/DI/ShadeSamples.hlsl:33 the shading pass: the
// reservoir's light times its weight, behind a final visibility ray.
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
  SceneRayFlags();
  if (id.x >= width || id.y >= height) return;
  if (all(id.xy == 0u)) {
    // This sun for the next request's temporal pass, colour 0 without it (never an older one's).
    di_last_sun[2u * DiParity()] = sun[uint2(0, 0)];
    di_last_sun[2u * DiParity() + 1u] = ((di_flags & DI_SUN) != 0u) ? sun[uint2(SUN_LIGHT_TEXEL, 0)] : 0.f;
  }
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(id.xy), false);
#if defined(DI_PAIR)
  float4 matte = 0.f, shine = 0.f;
  float2 brightness = 0.f;
#else
#if defined(DI_PARTS)
  float3 matte = 0.f, shine = 0.f;
#else
  float3 light = 0.f;
#endif
  RAB_LightSample kept = RAB_EmptyLightSample();
  float kept_weight = 0.f;
#endif
  if (RAB_IsSurfaceValid(surface)) {
    const RTXDI_DIReservoir reservoir = RTXDI_LoadDIReservoir(DiReservoirParameters(), id.xy, DI_SHADE_ARRAY);
    if (RTXDI_IsValidDIReservoir(reservoir)) {
      const RAB_LightInfo picked = RAB_LoadLightInfo(RTXDI_GetDIReservoirLightIndex(reservoir), false);
      const RAB_LightSample light_sample = RAB_SamplePolymorphicLight(picked, surface, RTXDI_GetDIReservoirSampleUV(reservoir));
      float weight = RTXDI_GetDIReservoirInvPdf(reservoir);
#if !defined(DI_PAIR)
      kept = light_sample;
      kept_weight = weight;
#endif
      if (light_sample.light != RTXDI_InvalidLightIndex && light_sample.light != SUN_LIGHT && light_sample.light != SKY_LIGHT && weight > 0.f
          && RAB_GetConservativeVisibility(surface, light_sample)) {
        // Before the lobes' cut [NV: dxvk-remix integrator_direct.slangh:234, :556-559]; the sun's share (kept_weight, StoreSun) has
        // its own smoke ray.
        weight *= TorchSmokeLeft(DiStart(surface, light_sample), light_sample.position, uint4(id.xy, frame, DIM_SMOKE_TORCH));
        const DiLocalLight torch = DiLightOf(light_sample.light, false);
        // With the fog between the lamp's point and here, before each lobe is cut [NV: dxvk-remix integrator_direct.slangh:234, :557-559].
        const float reaching = weight * TorchFogLeft(torch.real, light_sample.position, surface.position);
        // A torch under a plant's triangle gives it the matt light alone [NV: dx12_forest scene\light_sampling.h:141-187, by hit.geonrm].
        const bool shine_hidden = surface.face.plant && UnderTriangle(surface.face, light_sample.position - surface.origin);
#if defined(DI_PAIR)
        DiPairLight(surface.texel, surface.position, light_sample.light, false, light_sample.position, reaching, sun[uint2(1, 0)].xyz, matte.rgb, shine.rgb,
                    brightness, shine_hidden);
        matte.w = shine.w = distance(surface.position, light_sample.position);
#elif defined(DI_PARTS)
        DiLight(surface.texel, surface.position, torch, light_sample.position, matte, shine);
        if (shine_hidden) shine = 0.f;
        if (torch.real) {
          // As below, each lobe as the picture gets it.
          matte *= TorchSampleShare(matte * TwPointLightMatteColour(DiLightSurface(surface.texel, surface.position)) * reaching);
          shine *= TorchSampleShare(shine * reaching);
        }
        matte *= reaching;
        shine *= reaching;
#else
        if (torch.real) {
          // Each lobe is cut alone [NV: dxvk-remix integrator_direct.slangh:556-559].
          float3 matte, shine;
          DiLight(surface.texel, surface.position, torch, light_sample.position, matte, shine);
          if (shine_hidden) shine = 0.f;
          light = TorchSampleKept(matte * TwPointLightMatteColour(DiLightSurface(surface.texel, surface.position)) * reaching) + TorchSampleKept(shine * reaching);
        } else if (shine_hidden) {
          float3 matte, shine;
          DiLight(surface.texel, surface.position, torch, light_sample.position, matte, shine);
          light = matte * TwPointLightMatteColour(DiLightSurface(surface.texel, surface.position)) * reaching;
        } else {
          light = DiLight(surface.texel, surface.position, torch, light_sample.position) * reaching;
        }
#endif
      }
    }
  }
#if defined(DI_PAIR)
  pair_diffuse[id.xy] = matte;
  pair_specular[id.xy] = shine;
  torch_luminance[DiParity()][id.xy] = brightness;
#else
#if defined(DI_PARTS)
  DiStoreParts(id.xy, matte, shine);
#else
  DiStore(id.xy, surface.texel.w & 0xFFu, light);
#endif
  if ((di_flags & DI_SUN) != 0u) StoreSun(id.xy, surface, kept, kept_weight);
  if ((di_flags & DI_SKY) != 0u) StoreSky(id.xy, surface, kept, kept_weight);
#endif
}
