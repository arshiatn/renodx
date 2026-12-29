/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Path-Traced Torch Light's passes (PT DI step 4c, the PATH_DI builds: rt_di_initial / rt_di_temporal / rt_di_spatial /
// rt_di_shade): the light surface, the pass constants and the game's light, included after rt_scene.hlsli,
// rt_camera.hlsli and rt_light_tiles.hlsli and before rt_rtxdi_bridge.hlsli (whose PATH_DI bodies call these).
// A DI pixel (rt_lights' LIGHTS_DI build): a surface whose tile lists more than LIGHT_RAYS_ALWAYS lights it reaches, with
// Torch and Fire Lights "All" every surface (its picks from the whole list then, not from a tile's); its mask word 0 (each
// listed light dark in the game's shaders), its light history's word DI_PIXEL_WORD. The passes
// light it with RTXDI's pick of its tile's listed lights (the integrand: each listed light's game light times its
// visibility; an unlisted light keeps the game's unshadowed light, so it is no candidate: its target 0).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_SURFACE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_SURFACE_HLSLI_

#define TW_POINT_LIGHT_NVIDIA_SHINE  // a real torch's (DI_NVIDIA_SHINE)
#define TW_POINT_LIGHT_THROUGH       // a sheet's (LightSurfaceThrough)
#include "../material_id.hlsli"
#include "../tw_sun_light.hlsli"
#include "./rt_di_store.hlsli"
#include "./rt_sky.hlsli"
#include "./rt_sun.hlsli"
#include "./rt_sun_light.hlsli"

RWTexture2D<uint> light_mask : register(u22);
RWTexture2D<uint> light_history[2] : register(u32);
// The addon's light surface (bridge v32 rt_light_surface, RGBA32_UINT at the render pixels): x, y, z the G-buffer's
// channels 1-3 as RGBA8 (r in the low byte), w's low byte the pixel's light model (stencil & 3: TW_POINT_LIGHT_SLM or
// TW_POINT_LIGHT_SKIN; else no point light lights it), above it LIGHT_SURFACE_SHEET. Last trace's: the helper's copy.
RWTexture2D<uint4> light_surface : register(u78);
RWTexture2D<uint4> light_surface_previous : register(u79);

// The share of its matte light that the surface of light surface texel `texel` lets through (0: it is no sheet), as the paths' first surface has
// it (rt_path.hlsli SeenSheetShare). The memory's own lights ask it; the sun, which the game draws, with DI_SUN_SHEETS alone.
// src: spec:rtxpt@303b408:Rtxpt/Shaders/PathTracer/PathTracerHandleHit.hlsli:80-90 (one material for the seen surface and the later ones).
float LightSurfaceThrough(uint4 texel) { return ((texel.w & LIGHT_SURFACE_SHEET) != 0u) ? THIN_TRANSMITTANCE : 0.f; }

// The DI passes' constants (b2, rt_d3d12.hpp).
cbuffer DiPass : register(b2) {
  uint di_block_row_pitch;  // RTXDI_ReservoirBufferParameters (RTXDI's CalculateReservoirBufferParameters)
  uint di_array_pitch;
  uint di_flags;           // DI_*
  uint di_offset_mask;     // the neighbour offsets' count - 1
  float3 di_last_eye;      // the last trace's camera in this trace's space (0: not known or not moved)
#if defined(DI_GRADIENT)
  uint2 confidence_grid;  // rt_di_confidence.hlsl's words
#endif
};
// The last trace's reservoirs (DI_HISTORY_ARRAY), light surface, lights and light places are valid.
static const uint DI_HISTORY = 1u;
// Test switches (RENODX_TW_DI_TEST, rt_d3d12.hpp): no temporal pass, no spatial pass; the host works the bias correction's (bits
// 1-2) and the boiling filter's (128) into the block (rt_di_settings.hpp).
static const uint DI_NO_TEMPORAL = 8u;
static const uint DI_NO_SPATIAL = 16u;
// The DI textures' formats (rt_d3d12.hpp; rt_di_shade.hlsl DiStore): the slm texture R11G11B10_FLOAT, the skinlm one
// at the next bit; each else R16G16B16A16_FLOAT (dlaa_bridge.h's two).
static const uint DI_LIGHT_R11G11B10 = 32u;
// The sun is one more light of the memory (bridge RT_DI_SUN, R-2545): SUN_LIGHT, the solid ray for every pick, the exact ray
// for the shading alone (rt_sun_light.hlsli).
static const uint DI_SUN = 256u;
// The smoke's cards stand as boxes in `smoke_scene` (rt_d3d12.hpp smoke_boxes_built): the torches' final rays pay for them.
static const uint DI_SMOKE = 32768u;
// The last trace's scene is bound whole at `scene_previous`: the temporal bias ray asks it, and rt_di_gradient.hlsl's for this trace's pick
// (rt_d3d12.hpp; R-2520: not set before the host keeps that scene; t15 is bound in every list that runs these passes, set or not).
static const uint DI_LAST_SCENE = 512u;
// The history's two rules of RTX Remix's without a field in NVIDIA's block (rt_rtxdi_bridge.hlsli DiTemporalParameters), and the test
// switch that leaves the second, a turned surface's, out.
static const uint DI_HISTORY_REMIX = 1024u;
static const uint DI_NO_TURNING = 2048u;
// Real torches shine by NVIDIA's GGX (tw_point_light.hlsli TwPointLightNvidiaShine), not by the game's lobe.
static const uint DI_NVIDIA_SHINE = 8192u;
// render_motion holds this frame's motion (dlaa_bridge.h RT_SCENE_TRACE_MOTION), and its z the change of the view depth (RT_SCENE_MOTION_DEPTH).
static const uint DI_OBJECT_MOTION = 65536u;
static const uint DI_OBJECT_DEPTH = 131072u;
// The game's own sun draw lights both sides of cloth and sails, by the share in sun_share_tint's alpha (dlaa_bridge.h RT_SCENE_SUN_SHEETS); without
// it that draw gives the front the whole, and so must the target.
static const uint DI_SUN_SHEETS = 262144u;
// The sky is one more light of the memory, SKY_LIGHT (never without DI_SUN) [NV: RTXDI FullSample UserInterface.cpp:359-360, the
// direct light's memory brings the sky on what the camera sees, the paths bring it from the second surface on].
static const uint DI_SKY = 4096u;
// The last DI request had the sky in it too. Else this trace's sky has no place among the last trace's lights, and RTXDI's count leaves the
// old samples, which never tried it, out for it [NV: RTXDI FullSample PrepareLightsPass.cpp:425-435, DI\TemporalResampling.hlsli:199-226].
static const uint DI_SKY_LAST = 16384u;

// The sun's index among the lights (rt_light_list.hpp SUN_LIGHT): behind every torch, the same in each trace.
static const uint SUN_LIGHT = 32768u;
// The sky's, behind it (rt_light_list.hpp SKY_LIGHT).
static const uint SKY_LIGHT = 32769u;
// The start of each DI pixel's sun rays from its position (PixelSunStart toward the disk's middle), this trace's at DiParity(),
// the last's at the other, as di_origin has the torches' [NV: RTXDI FullSample RAB_VisibilityTest.hlsli:19-29, one start a
// surface for every shadow ray; RTX Remix RtxdiApplicationBridge.slangh:1052-1059 keeps one of both frames, along the normal]
// [OURS OP-232: as an offset in x, y and z: this start goes toward the sun, and working it out again would cost a ray at every
// ask and, for a last surface, the last camera].
RWTexture2D<float4> di_sun_origin[2] : register(u129);
// The sun as the last DI request had it: two texels (the way toward it, its colour) a half, in turns by DiParity(). Written by
// rt_di_shade, colour 0 without the sun [NV: RTXDI FullSample RAB_LightInfo.hlsli:30, the last frame's lights kept].
RWStructuredBuffer<float4> di_last_sun : register(u181);
// The sky's light arriving at each render pixel by the memory's pick, without its base colour, 0 where another light was kept: rt_di_shade's,
// for rt_pt_final.hlsl (PT_SKY_DIRECT).
RWTexture2D<float4> di_sky : register(u182);

// The reservoirs' arrays, by the host's block (rt_di_settings.hpp DiPages): the last trace's shading's (the temporal reuse's
// history), the initial pass's and the temporal pass's (which loads the initial reservoir at its own pixel only and stores over
// it), the spatial pass's and the shading's. With two arrays the last is the history's own: only rt_di_gradient.hlsl reads the
// history after the spatial pass, and its frames have three.
#define DI_HISTORY_ARRAY di_settings.bufferIndices.temporalResamplingInputBufferIndex
#define DI_INITIAL_ARRAY di_settings.bufferIndices.initialSamplingOutputBufferIndex
#define DI_TEMPORAL_ARRAY di_settings.bufferIndices.temporalResamplingOutputBufferIndex
#define DI_SHADE_ARRAY di_settings.bufferIndices.shadingInputBufferIndex

// The light history's set this trace writes (rt_lights' parity_written); the last trace's is the other.
// ours: the light history's two sets alternate each trace, as rt_lights writes them.
uint DiParity() {
  return ((path_flags & PATH_AMBIENT_PARITY) != 0u) ? 0u : 1u;
}

// The start of a pixel's rays from its position, as the DI passes keep it (di_origin): where rt_lights' start (off a planar surface along the
// normal from the depth, else toward the camera; past a hidden shape with Rays Start Past Hidden Shapes) [OURS OP-043: the depth
// and the traced shapes are two geometries, a ray from the depth's point would meet its own surface; RTXDI's starts there with TMin
// 0.001 (ATN 12-20, Q12)]. Ours: a half-float offset (8 bytes a pixel; at most ~0.7 mm off for StartPast's 1.5 m, under
// SurfaceOffset's 3 mm), rounded for its first pass too, so every pass's origin is the same float.
float3 DiRayStart(uint2 pixel, float4 position, float4 start_place, float3 normal) {
  float3 start = StartPast(RayOrigin(start_place, normal, Planar(int2(pixel), position, normal)), start_place);
  // On drawn ground the offset is metres (StartPlace) and its rounding past LeavingOrigin's step: that far off along the normal first.
  if (OnTracedGround(start_place)) start += normal * (length(start - position.xyz) * (1.f / 1024.f));
  return f16tof32(f32tof16(start - position.xyz));
}
// Whether the draw gave the pixel's triangle: the kept start is the drawn place then, and every ray, the sky's too, takes its step from there
// (rt_scene.hlsli RayStart), as the paths' do. di_origin's w says so by the distance with its sign turned [OURS OP-685: one half float for both facts;
// a late surface's neighbour asks the distance]. DiSkyStep's can be below 0 too, but is a quarter of a pixel or 3 mm and a thousandth of the distance.
bool AtDrawnPlace(float4 kept_start, float4 position) { return kept_start.w < -0.5f * position.w; }
// How far off the place of a pixel without one its rays toward the sky start: along its shading normal, below 0 toward the camera, 0 on the traced ground
// (DiSkyStart). The start of the paths' first rays (rt_rtxdi_pt_bridge.hlsli RAB_GetGBufferSurface), for either brings the first surface's sky
// and must meet the same things [NV: one start a surface, for its direct light's rays and its paths': RTXPT RtxdiApplicationBridge.hlsli:298-311 with
// PathTracerHandleHit.hlsli:75 (ComputeNewRayOrigin); one place for all rays of the direct light: RTXDI-Library DI\InitialSampling.hlsli:527. RTXDI's
// FullSample has two: RAB_VisibilityTest.hlsli:19-29, RAB_PathTracer.hlsli:161-173. The length: NRD-Sample RaytracingShared.hlsli:56-62].
// [OURS OP-043: where no triangle is known the torches keep DiRayStart, 3 mm and a thousandth of the distance. From there, 5 cm off a leaf at 47 m, the ray was past what the
// paths' meets: against the paths' own first rays 2.2 % more sky in a night city, a quarter more on its trees. Nearer to the true light than that, not
// it: RTXPT's 4 ulps on the drawn triangle are (R-2381).] On the traced ground: the torches' start, up to a thousandth of the way off the paths'.
// A shiny surface's paths leave along its plane, these along its shading normal as a matte one's: a cosine of a quarter of a pixel apart.
float DiSkyStep(uint2 pixel, float4 position, float4 start_place, float3 normal) {
  float step_off = 0.f;
  if (!OnTracedGround(start_place)) {
    step_off = PlacesFromEye() ? QuarterPixel(position.xyz) : (Planar(int2(pixel), position, normal) ? 1.f : -1.f) * SurfaceOffset(position.w);
  }
  return f16tof32(f32tof16(step_off));  // kept as a half float (di_origin's w), the same for every pass
}
// Where that is, from `place`; `traced`: the start on the traced ground.
float3 DiSkyStart(float3 place, float3 normal, float step_off, float3 camera, float3 traced) {
  if (step_off == 0.f) return traced;
  return place + ((step_off > 0.f) ? normal : normalize(camera - place)) * abs(step_off);
}

// The sun of this trace, or `last`: of the last DI request.
struct DiSun {
  float4 toward;  // the way toward the middle of its disk, w 0: no sun
  float4 light;   // its colour times the game's diffuse scale, which is w
};
DiSun DiSunOf(bool last) {
  DiSun result;
  result.toward = last ? di_last_sun[2u * (1u - DiParity())] : sun[uint2(0, 0)];
  result.light = last ? di_last_sun[2u * (1u - DiParity()) + 1u] : sun[uint2(SUN_LIGHT_TEXEL, 0)];
  return result;
}

// Torch `index` of this trace's whole list, or `last`: of the last trace's as that trace had it (rt_scene.hlsli lights_all).
struct DiLocalLight {
  float4 place;  // xyz its world position, w its reach
  float3 colour;
  bool linear_falloff;
  bool real;  // torch_falloff.hlsli
};
DiLocalLight DiLightOf(uint index, bool last) {
  const ListedLight torch = ListedLightOf(index, last);
  DiLocalLight light = {torch.place, torch.colour, (torch.kind & LIGHT_LINEAR) != 0u, (torch.kind & TORCH_REAL) != 0u};
  if (last && trace_step.w != 0.f) light.place.xyz += trace_step.xyz;  // kept from the last trace's eye
  return light;
}

// The game's light of local light `light` at a light surface (its point-light shader with visibility 1, at the light's
// centre; slm, skinlm: the game's two light models; no ambient occlusion on either, R-2412). The DI passes' one
// evaluation of it: the target (rt_rtxdi_bridge.hlsli) and the shading both call this. Highdef only: the addon leaves
// the lowdef shaders' lights to the game (none drawn in any timing capture), so no lowdef light reaches DI. Deviation
// from the game's shader (it takes the colour as sent, unclamped): the colour at 0 and up, as the paths' LightArriving
// takes it (rt_scene.hlsli), so no light is negative (fa9_ U3: the one source of negative DI light found; B2).
// `light_point`: the point of the light's sphere that the pass picked, or its centre. The game's light is the same for every
// point; a real one (torch_falloff.hlsli) lights the same material from that point, its light there over the point's chance, and
// shines by NVIDIA's lobe (DI_NVIDIA_SHINE).
// src: commit:01010d235 TwPointLight, the game's 40 point-light shaders (bit-exact on WARP, test/tw_point_light).
// TW_POINT_LIGHT_PARTS (the DI passes): in TwPointLight's two parts as well. DI_PAIR: from the eye `seen_from`, this trace's or the last's.
float3 DiLight(uint4 texel, float3 position, DiLocalLight light, float3 light_point
#if defined(DI_PAIR)
               , float3 seen_from
#endif
#if defined(TW_POINT_LIGHT_PARTS)
               , out float3 matte, out float3 shine
#endif
               ) {
  // The game's point-light surface at the pixel from its light surface texel (rt_di_store.hlsli DiLightSurface's lines: a
  // call to it here gives other bytes).
  TwPointLightSurface surface;
  surface.channel_1 = float4(texel.x & 0xFFu, (texel.x >> 8u) & 0xFFu, (texel.x >> 16u) & 0xFFu, texel.x >> 24u) / 255.f;
  surface.channel_2 = float4(texel.y & 0xFFu, (texel.y >> 8u) & 0xFFu, (texel.y >> 16u) & 0xFFu, texel.y >> 24u) / 255.f;
  surface.channel_3 = float4(texel.z & 0xFFu, (texel.z >> 8u) & 0xFFu, (texel.z >> 16u) & 0xFFu, texel.z >> 24u) / 255.f;
  surface.position = position;
  surface.model = texel.w & 0xFFu;
  // dev: commit:5c04b1019: the colour at 0 and up, the game's shader takes it unclamped; no DI light is negative (B2).
  const float3 colour = max(light.colour, 0.f);
  const float diffuse_scale = sun[uint2(SUN_LIGHT_TEXEL, 0)].w;
  float3 light_to_pixel;
  float falloff = TwPointLightFalloff(position, light.place, light.linear_falloff, light_to_pixel);
  if (light.real) {
    light_to_pixel = normalize(position - light_point);
    falloff = RealLightFalloff(light.place, colour * ((diffuse_scale > 0.f) ? diffuse_scale : 1.f), light.linear_falloff, position, light_point);
  }
  return TwPointLightAlong(surface, light_to_pixel, falloff, colour,
#if defined(DI_PAIR)
                           seen_from,
#else
                           sun[uint2(1, 0)].xyz,
#endif
                           diffuse_scale, 1.f, false, light.real && (di_flags & DI_NVIDIA_SHINE) != 0u, 0.f, LightSurfaceThrough(texel)
#if defined(TW_POINT_LIGHT_PARTS)
                           , matte, shine
#endif
                           );
}
#if defined(TW_POINT_LIGHT_PARTS)
#if defined(DI_PAIR)
float3 DiLight(uint4 texel, float3 position, DiLocalLight light, float3 light_point, out float3 matte, out float3 shine) {
  return DiLight(texel, position, light, light_point, sun[uint2(1, 0)].xyz, matte, shine);
}
#endif
// The whole light alone: the pick's target (rt_rtxdi_bridge.hlsli).
float3 DiLight(uint4 texel, float3 position, DiLocalLight light, float3 light_point) {
  float3 matte, shine;
  return DiLight(texel, position, light, light_point, matte, shine);
}
#endif
#if defined(DI_PAIR)
// A reservoir's light at a light surface as NVIDIA's NRD takes it: `matte` and `shine` without the material's colours, before its ray.
// `brightness`: how bright each part is with them (x matte, y shine), as the half floats of torch_luminance hold it
// [NV: RTXDI FullSample ShadeSamples.hlsl:63, :78; ComputeGradients.hlsl:158]. `shine_hidden`: a torch under a plant's triangle, the matt light
// alone (rt_di_shade.hlsl).
void DiPairLight(uint4 texel, float3 position, uint light, bool last, float3 light_point, float weight, float3 seen_from, out float3 matte, out float3 shine,
                 out float2 brightness, bool shine_hidden = false) {
  const DiLocalLight torch = DiLightOf(light, last);
  const TwPointLightSurface surface = DiLightSurface(texel, position);
  DiLight(texel, position, torch, light_point, seen_from, matte, shine);
  if (shine_hidden) shine = 0.f;
  if (torch.real) {
    // Each lobe as the picture gets it, the material's colour in it, is cut to TORCH_SAMPLE_MOST [NV: dxvk-remix
    // integrator_direct.slangh:556-559].
    matte *= TorchSampleShare(matte * TwPointLightMatteColour(surface) * weight);
    shine *= TorchSampleShare(shine * weight);
  }
  const float3 whole_shine = shine * weight;
  matte = DiKept(matte * weight);
  shine = DiKept(whole_shine / TwPointLightShineColour(surface));
  brightness = f16tof32(f32tof16(float2(Luminance(matte * TwPointLightMatteColour(surface)), Luminance(DiKept(whole_shine)))));
}
#endif

#if defined(LAST_SCENE_PASS) && !defined(DI_CONSERVATIVE)
#error "LAST_SCENE_PASS needs DI_CONSERVATIVE: a leaf's alpha test would read a record through a hit in the last trace's scene"
#endif

// Whether a ray from `origin` reaches `light_point` (it ends at VisibilityReach, as rt_lights' rays); `face`: the drawn triangle of the
// surface whose kept start `origin` is (rt_scene.hlsli RayStart); `last`: in the
// last trace's scene, the same ray (LAST_SCENE_PASS and DI_GRADIENT alone) [NV: RTX Remix's two branches,
// shaders\rtx\algorithm\visibility.slangh:390-405].
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:166 RAB_GetConservativeVisibility's ray, traced as rt_lights'
// LightRayReaches.
#if defined(LAST_SCENE_PASS) || defined(DI_GRADIENT)
bool DiVisible(float3 origin, float3 light_point, DrawnFace face, bool last = false) {
#else
bool DiVisible(float3 origin, float3 light_point, DrawnFace face) {
#endif
  const float3 to_light = light_point - origin;
  const float light_distance = length(to_light);
  // src: commit:6c81d89c5 rt_lights.cs_6_5.hlsl:85, its reach test: a light point within LIGHT_RAY_FLOOR of the ray
  // origin (or a NaN distance) gets no ray and keeps its bit (the game's unshadowed light), so DiVisible reads it
  // visible (it read shadowed before pdf_1127, darker than the bits; W4 part 8). Exact for the light's centre (without
  // Ray Reconstruction); under it the disk point from DI's half-float origin, at most ~0.7 mm off (4K census: 0 such
  // lights).
  if (!(light_distance > LIGHT_RAY_FLOOR)) return true;
  if (UnderLitFace(face, to_light / light_distance)) return false;
  const float3 start = LightRayStart(origin, face, to_light / light_distance);
  const float3 to_point = light_point - start;  // aimed again from where the ray leaves
  const float reach = length(to_point);
#if !defined(DI_CONSERVATIVE)
#if defined(DI_GRADIENT)
  if (!last)
#endif
  {
    KnowSoldier(face);  // the quick ray below meets no flat soldier
    const uint card_before = start_card;
    start_card = face.soldier - 1u;
    const bool blocked = OCCLUDED_KIND_A_FROM(start, to_point / max(reach, 1e-6f), RayBegin(face, SHADE_RAY_OFFSET),
                                              any(face.normal != 0.f) ? PlaceReach(reach, SHADE_RAY_OFFSET) : VisibilityReach(reach, SHADE_RAY_OFFSET),
                                              NO_GRASS_SMOKE);
    start_card = card_before;
    return !blocked;
  }
#endif
#if defined(DI_CONSERVATIVE) || defined(DI_GRADIENT)
  // RTXDI's conservative ray, the initial samples' and the reuse passes' (build.ps1; the shading's ray above is exact): the
  // solid surfaces alone (OccludedSolid's first query, without its alpha-tested CUT_OUTS one), so a leaf or cut-out never
  // blocks it: visibility only ever over-counted, the mean kept, more noise where leaves shadow torches.
  // src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:166 RAB_GetConservativeVisibility; [NV: RTXDI FullSample
  // RtxdiApplicationBridge\RAB_VisibilityTest.hlsli:37 (non-opaque geometry culled), :82 the final ray].
  // [OURS OP-536: rt_di_gradient.hlsl's ray in the last trace's scene is this one too, to the exact ray's end. NVIDIA's asks leaves and what is
  // half clear there as well (FullSample ShadingHelpers.hlsli:91-94, GetFinalVisibility). A leaf hit there can not be read here: the records and
  // UVs of what moves are this trace's alone (rt_scene.hlsli scene_previous; R-2735 C6h). So it is let through, as RTX Remix lets through a hit
  // of that scene whose surface is gone (visibility.slangh:69-73: less bias than a wrong shade). What stands still never changes by it: this
  // trace's exact ray saw the light, so no solid thing that stands still is before it.]
  RayDesc ray;
  ray.Origin = start;
  ray.Direction = to_point / max(reach, 1e-6f);
#if defined(DI_GRADIENT)
  ray.TMin = RayBegin(face, SHADE_RAY_OFFSET);  // 0 but at a drawn place: the origin is already off the surface (rt_di_initial's stored origin, B1)
  ray.TMax = any(face.normal != 0.f) ? PlaceReach(reach, SHADE_RAY_OFFSET) : VisibilityReach(reach, SHADE_RAY_OFFSET);
#else
  ray.TMin = RayBegin(face, REUSE_RAY_OFFSET);
  ray.TMax = any(face.normal != 0.f) ? PlaceReach(reach, REUSE_RAY_OFFSET) : VisibilityReach(reach, REUSE_RAY_OFFSET);
#endif
  SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) query;
#if defined(LAST_SCENE_PASS) || defined(DI_GRADIENT)
  if (last) {
    ray.Origin -= trace_step.xyz;  // that scene stands from its own trace's eye (0: none)
    query.TraceRayInline(scene_previous, RAY_FLAG_NONE, NO_GRASS_SMOKE, ray);
  } else {
    query.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE, ray);
  }
#else
  query.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE, ray);
#endif
  query.Proceed();
  return query.CommittedStatus() != COMMITTED_TRIANGLE_HIT;
#endif
}
#if defined(DI_CONSERVATIVE) && defined(LATE_SURFACE)
// The other builds' exact ray, for the one program that reuses picks and lights with them too (rt_late_torches.hlsl) [NV: RTXDI FullSample
// RtxdiApplicationBridge\RAB_VisibilityTest.hlsli:37 the reuse's ray, :82 the last one].
bool DiVisibleExact(float3 origin, float3 light_point) {
  const float3 to_light = light_point - origin;
  const float light_distance = length(to_light);
  if (!(light_distance > LIGHT_RAY_FLOOR)) return true;
  return !OCCLUDED_KIND_A(origin, to_light / light_distance, VisibilityReach(light_distance, SHADE_RAY_OFFSET), NO_GRASS_SMOKE);
}
#endif

#if defined(SMOKE_READ)
// The share of a torch's light that the smoke between it and `origin` leaves. The torch's final ray pays for what is half clear,
// the reservoirs' own rays do not [NV: RTXDI fdbd9b3 ShadingHelpers.hlsli:80-96, RAB_VisibilityTest.hlsli:34-66, :82-139]. The end
// and the floor are DiVisible's. Under SMOKE_FAINT by chance, `lanes` its random number [NV: Enderton et al., I3D 2010; Falcor 2
// 897e642 intersector.slang:75-86, :227-238].
float TorchSmokeLeft(float3 origin, float3 light_point, uint4 lanes) {
  const float3 to_light = light_point - origin;
  const float ray_length = length(to_light);
  if ((di_flags & DI_SMOKE) == 0u || !(ray_length > LIGHT_RAY_FLOOR)) return 1.f;
  return SmokeAlong(origin, to_light / ray_length, VisibilityReach(ray_length, SHADE_RAY_OFFSET), light_point, SMOKE_FAINT, Random(lanes));
}
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_SURFACE_HLSLI_
