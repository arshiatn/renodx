/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// RTXDI's application bridge (RAB) for Torch Light in Path-Traced GI's ReGIR (PT DI step 3, T2; the PATH_REGIR builds:
// every includer of rt_path.hlsli and rt_regir_presample.hlsl). It calls NVIDIA's RTXDI-Library 3.2 (NVIDIA RTX
// SDKs License; build.ps1 compiles its headers from the unmodified copy in build\downloads\rtxdi: not part of this
// file; the helper's notices, credits.hpp, carry NVIDIA's sentence). This software contains source code provided by
// NVIDIA Corporation.
// The local lights are the whole list's (rt_scene.hlsli lights_all), a light the index of one: the ReGIR cells (an onion around the
// camera, b4's regir) hold RIS picks of them by what each could give the cell, chosen among a power tile's (picks by the
// lights' powers alone, rt_light_pdf.hlsl; REGIR_LOCAL_LIGHT_PRESAMPLING_MODE_POWER_RIS). A surface the paths meet
// resamples a few of its cell's picks, outside the onion of a power tile's, by what they give it (rt_path.hlsli
// TorchLight).
// InitialSampling.hlsli holds ReGIR's cell pick; dxc checks every body it holds, so its RAB functions this bridge does
// not use are here as stubs (DI's initial sampling, step 4c, gives them their meaning).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RTXDI_BRIDGE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RTXDI_BRIDGE_HLSLI_

#include "./rt_nrd_normal.hlsli"

// The picks, (light, its RIS weight) a slot: the power tiles' (RegirLightTiles), the sky's (SkyTiles), then the cells', lights-per-cell
// slots a cell (rt_d3d12.hpp REGIR_CELLS).
RWBuffer<uint2> regir_cells : register(u76);
#define RTXDI_RIS_BUFFER regir_cells

struct RAB_Surface {
  float3 origin;
  float3 normal;
#if defined(PATH_DI)
  // Path-Traced Torch Light (PT DI step 4c, rt_di_surface.hlsli): a DI pixel's (normal: the game's, origin: its rays'
  // start) world position, its distance from the camera (positions' w; 0: no DI surface), its view Z (RTXDI's linear
  // depth), light surface texel and its tile's listed lights.
  float3 position;
  float depth;
  float view_depth;
  uint4 texel;
  uint4 members;
  float3 sun_origin;  // its sun rays' start (DI_SUN: di_sun_origin)
  float3 sky_origin;  // its sky rays' (DI_SKY: DiSkyStart)
  float transmittance;  // the share of its matte light that it lets through (rt_di_surface.hlsli LightSurfaceThrough); 0: a solid
  DrawnFace face;  // its drawn triangle, by the frame that showed it; with a normal both starts are the drawn place itself (rt_scene.hlsli RayStart)
  uint turned;     // 0xFFFFFF where TurnToFace turned the normal's bytes
#if defined(LATE_SURFACE)
  float3 plane;  // its triangle's normal (rt_late_torches.hlsli), whose start is a finished one: no `face`
#endif
#endif
};
struct RAB_LightInfo {
  uint index;
#if defined(PATH_DI)
  bool last;  // a light of the last trace's list (its index there), as that trace had it (rt_di_surface.hlsli DiLightOf)
#endif
};
struct RAB_LightSample {
  float3 position;
#if defined(PATH_DI)
  uint light;  // its light (RTXDI_InvalidLightIndex: none)
  bool last;   // as RAB_LightInfo's
  float solid_angle_pdf;  // the cone's (tw_rt_di 13 reads it; RTXDI skips an analytic light's: every one but the sky), the sky's SKY_TEXEL_DENSITY
  float3 direction;       // SUN_LIGHT: the way toward its point (it has no position); SKY_LIGHT: toward its part of the sky
#endif
#if defined(LAST_SCENE_PASS)
  bool moved;  // asked for a history whose surface moved: DiMovedSurface's
#endif
};

#include "Rtxdi/Utils/RandomSamplerState.hlsli"
#include "Rtxdi/DI/ReSTIRDIParameters.h"

#include "../rr_specular.hlsli"

#if defined(PATH_DI)
#include "./rt_light_point.hlsli"

// With `previous` a light of the last trace's list, by its index there and with that trace's place and colour.
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:117 RAB_LoadLightInfo. [NV: RTXDI FullSample
// RtxdiApplicationBridge\RAB_LightInfo.hlsli:30: the light data keeps the last frame's lights too]
// Only the DI passes' (PATH_DI): RTXDI's ReSTIR PT asks for the previous frame's light by this frame's index, so its
// module must not take this one.
RAB_LightInfo RAB_LoadLightInfo(uint index, bool previous) {
  RAB_LightInfo light;
  light.index = index;
  light.last = previous;
  return light;
}
#else
RAB_LightInfo RAB_LoadLightInfo(uint index, bool previous) { return (RAB_LightInfo)index; }
#endif
RAB_LightInfo RAB_EmptyLightInfo() { return (RAB_LightInfo)0; }
// No compact copies in the cells: a light is its index.
bool RAB_StoreCompactLightInfo(uint slot, RAB_LightInfo light) { return false; }
RAB_LightInfo RAB_LoadCompactLightInfo(uint slot) { return (RAB_LightInfo)0; }
float3 RAB_GetSurfaceWorldPos(RAB_Surface surface) { return surface.origin; }

// What a light gives a surface within `radius` of `center` on average, no angle; 0 only where it reaches no surface that
// takes the cell's lights.
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:154 RAB_GetLightTargetPdfForVolume. [NV: RTXDI FullSample
// PolymorphicLight.hlsli:266-275, RTXPT Rtxpt\Shaders\PathTracer\Lighting\PolymorphicLight.hlsli:304-313: a point light's
// colour at its falloff from the volume's average distance (:107, a fitted curve)], the falloff the game's (LightLinear's
// kinds). A real torch's own is that inverse square, the same average distance, without an end [NV: RTXPT the same, :70-80, :304-313].
float RAB_GetLightTargetPdfForVolume(RAB_LightInfo light, float3 center, float radius) {
  const ListedLight torch = ListedLightOf(light.index, false);
  const float reach = torch.place.w;
  const float light_distance = distance(torch.place.xyz, center);
  const float inside = max(light_distance - radius, 0.f);
  const float outside = max(light_distance - 4.3f * radius, 0.f);
  const float spread = light_distance + 1.1547f * radius;
  const float average = light_distance + radius * radius * radius / (spread * spread);
  if ((torch.kind & TORCH_REAL) != 0u) return Luminance(max(torch.colour, 0.f)) * TorchFalloff((torch.kind & LIGHT_LINEAR) != 0u, average, reach);
  if (outside >= reach) return 0.f;
  // [OURS: the game's lights end at their reach, RTXDI's inverse square never reaches 0, so the weight keeps a least value
  // where a surface could still take the light. Halfway from the volume's nearest point to the reach: a light gives a
  // surface of the volume at most 4 (2: linear) times its weight. And a 16th for a light that reaches none of the volume but
  // a surface that reads the cell from outside it: RTXDI's jittered reads come from up to 4.3 radii away (the most over the
  // onion's cells, below the camera and above it; near the ground 1 to 7 % of the reads from past 1), and without it the
  // paths' torch light was 0.2 to 0.4 % too dark (tw_rt_di 17; a 4th or an 8th was noisier).]
  const float falloff = 1.f - min(average, min(0.5f * (inside + reach), lerp(reach, outside, 0.0625f))) / reach;
  // guard output: a negative colour the addon sends counts as 0, as LightArriving's (rt_scene.hlsli) and DiLight's
  // (B2); box O-MA3 (the census of AddLocalLight colours).
  return Luminance(max(torch.colour, 0.f)) * (((torch.kind & LIGHT_LINEAR) != 0u) ? falloff : falloff * falloff);
}

// InitialSampling.hlsli's others (not called here).
#if defined(PATH_DI)
RAB_LightSample RAB_EmptyLightSample() {
  RAB_LightSample light_sample = (RAB_LightSample)0;
  light_sample.light = RTXDI_InvalidLightIndex;
  return light_sample;
}
#if defined(LAST_SCENE_PASS)
static RAB_Surface di_today;  // the pass's own pixel's, set by its main
// Whether the history's surface is gone from its last place (rt_camera.hlsli SurfaceGone, each light by its own start). With the last
// trace's scene never: it is still there.
bool DiHistoryMoved(RAB_Surface history, uint light) {
  return (di_flags & DI_LAST_SCENE) == 0u
         && SurfaceGone(float4(history.position, history.depth), (light == SUN_LIGHT) ? history.sun_origin : ((light == SKY_LIGHT) ? history.sky_origin : history.origin), history.face);
}
// The surface such a history is weighed at, its light sample, its target and its ray: this pixel's place and material of today, the
// history's shading normal [NV: RTX Remix RtxdiApplicationBridge.slangh:1026-1068, which NVIDIA's reuse asks for all three: its RTXDI's
// ResamplingFunctions.slangh:716-752], and the history's tile list [Lin et al. 2022 eq. 15, Wyman et al. 2023 Tip 3.11 + 7.1.1: a sample
// counts where its own pixel could have picked it].
RAB_Surface DiMovedSurface(RAB_Surface history) {
  RAB_Surface surface = di_today;
  surface.normal = history.normal;
  surface.texel.x = (di_today.texel.x & 0xFF000000u) | (history.texel.x & 0xFFFFFFu);  // the game's light reads the normal there
  surface.turned = history.turned;
  surface.members = history.members;
  return surface;
}
#endif
// Where a surface's ray toward `direction` leaves from, `sky`: toward the sky: its start for that light, and on a sheet the other side of it for a light
// that stands there. The side by the shading normal, as the target takes the light (rt_scene.hlsli SideCosine); the start's own is asked too: a drawn
// cloth's normal can turn away from the camera, and the start is on the camera's side. Behind, a torch's ray stands off by RayOrigin's step, not by the
// origin turned round, which may stand past a hidden shape; the sky's by its own start's (DiSkyStep), as the paths' first ray there
// (rt_rtxdi_pt_bridge.hlsli `behind`), last frame's by the step kept then.
// src: spec:rtxpt@303b408:Rtxpt/Shaders/PathTracer/PathTracerNEE.hlsli:173-189, Surface/ShadingData.hlsli:133-136 (the start on the light's side);
// the sky's length: NRD-Sample RaytracingShared.hlsli:56-62 (DiSkyStep). The join of the two is OURS: RTXPT has one step for both [OURS OP-043].
float3 DiStartToward(RAB_Surface surface, float3 direction, bool sky) {
  const float3 start = sky ? surface.sky_origin : surface.origin;
  if (!(surface.transmittance > 0.f)) return start;
  const float side = dot(surface.normal, direction);
  if (side * dot(surface.normal, start - surface.position) >= 0.f) return start;
  if (any(surface.face.normal != 0.f)) return surface.position;  // the drawn place, no shape hidden before it; its ray takes its own step (RayStart)
  return surface.position + surface.normal * (sign(side) * (sky ? distance(start, surface.position) : SurfaceOffset(surface.depth)));
}
// The same toward a light sample (not the sun's), by the direction its target reads: the game's light comes from its centre, a real torch's from
// the picked point (DiLight).
float3 DiStart(RAB_Surface surface, RAB_LightSample light_sample) {
  const bool sky = light_sample.light == SKY_LIGHT;
  if (sky || !(surface.transmittance > 0.f)) return DiStartToward(surface, light_sample.direction, sky);
  const DiLocalLight torch = DiLightOf(light_sample.light, light_sample.last);
  return DiStartToward(surface, (torch.real ? light_sample.position : torch.place.xyz) - surface.position, false);
}
// A sky sample's density over solid angle: one over the angle of a texel of the map's importance, the same for each (rt_env.hlsli's square is
// equal-area) [NV: RTXPT PolymorphicLight.hlsli:596; RTXDI FullSample PolymorphicLight.hlsli:764-765].
// [OURS OP-559: without a map too, where FullSample's is a whole sphere's: last frame's weights hold it, and the map comes and goes.]
static const float SKY_TEXEL_DENSITY = ENV_IMPORTANCE_SIZE * ENV_IMPORTANCE_SIZE / 12.5663706f;

// A surface's drawn triangle as the ray of DiStart has it (rt_scene.hlsli FaceToward): on a sheet the side the light stands on. The sun's ray has no such rule.
DrawnFace DiFace(RAB_Surface surface, RAB_LightSample light_sample) {
  if (light_sample.light == SUN_LIGHT || !(surface.transmittance > 0.f)) return surface.face;
  float3 direction = light_sample.direction;
  if (light_sample.light != SKY_LIGHT) {
    const DiLocalLight torch = DiLightOf(light_sample.light, light_sample.last);
    direction = (torch.real ? light_sample.position : torch.place.xyz) - surface.position;
  }
  return FaceToward(surface.face, surface.normal, direction, surface.transmittance);
}
// A point of the light seen from the surface's ray origin, `uv` in 0-1 each: under Ray Reconstruction of a sphere of
// radius light_size, even over the solid angle it covers there (its near side), else its centre.
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:160 RAB_SamplePolymorphicLight. [NV: RTXPT
// Rtxpt\Shaders\PathTracer\Lighting\PolymorphicLight.hlsli:107 SphereLight::CalcSample, :278 PointLight::CalcSample]. The
// target is the light from that point over this pdf (RAB_GetLightSampleTargetPdfForSurface): the game's light, which its shader
// takes from the light's centre, is the same for every point. A surface inside the sphere takes its centre [NV: the forest
// sample's shaders/scene/light_sampling.h:44-46; RTXPT's gets no light there].
// A real torch (torch_falloff.hlsli) is a sphere with every denoiser, its light the point's own, so the point is the one the lit
// place sees [NV: RTXPT the same file, :107]; the shadow ray goes to it from the ray origin.
// The sun: a point of its disk, evenly over it, as the hybrid's own sun ray takes them [NV: RTXDI FullSample
// PolymorphicLight.hlsli DirectionalLight::calcSample].
// The sky: the direction of a point of its map's square, its position far along it from the surface's sky origin [NV: RTXDI FullSample
// PolymorphicLight.hlsli:750-793 EnvironmentLight::CalcSample]: as far as the paths go (sky_range), so that they and the memory ask the same ray.
RAB_LightSample RAB_SamplePolymorphicLight(RAB_LightInfo light, RAB_Surface surface, float2 uv) {
  RAB_LightSample light_sample = RAB_EmptyLightSample();
#if defined(LAST_SCENE_PASS)
  // (A light of the last list is asked for at a history's surface alone, RTXDI's bias correction.)
  light_sample.moved = light.last && DiHistoryMoved(surface, light.index);
  if (light_sample.moved) surface = DiMovedSurface(surface);  // the light's point
#endif
  if (light.index == SUN_LIGHT) {
    if ((di_flags & DI_SUN) != 0u) {
      light_sample.direction = SunLightPoint(DiSunOf(light.last).toward.xyz, uv);
      light_sample.solid_angle_pdf = 1.f;
      light_sample.light = light.index;
      light_sample.last = light.last;
    }
  } else if (light.index == SKY_LIGHT) {
    if ((di_flags & DI_SKY) != 0u) {
      light_sample.direction = EnvDirection(uv);
      light_sample.solid_angle_pdf = SKY_TEXEL_DENSITY;
      light_sample.position = DiStartToward(surface, light_sample.direction, true) + light_sample.direction * sky_range;
      light_sample.light = light.index;
      light_sample.last = light.last;
    }
    // (A light of the last list is a place in it: RAB_TranslateLightIndex, or the last trace's own reservoir's.)
  } else if (light.last || light.index < listed_lights) {
    const DiLocalLight torch = DiLightOf(light.index, light.last);
    light_sample.light = light.index;
    light_sample.last = light.last;
    light_sample.position = LightPoint(torch.real ? surface.position : surface.origin, torch.place.xyz,
                                       (torch.real || (flags & RECONSTRUCTED) != 0u) ? light_size : 0.f, uv, torch.real, light_sample.solid_angle_pdf);
  }
  return light_sample;
}
#else
RAB_LightSample RAB_EmptyLightSample() { return (RAB_LightSample)0; }
RAB_LightSample RAB_SamplePolymorphicLight(RAB_LightInfo light, RAB_Surface surface, float2 uv) { return RAB_EmptyLightSample(); }
#endif
#if defined(PATH_DI)
float RAB_LightSampleSolidAnglePdf(RAB_LightSample light_sample) { return light_sample.solid_angle_pdf; }
#else
float RAB_LightSampleSolidAnglePdf(RAB_LightSample light_sample) { return 0.f; }
#endif
#if defined(PATH_DI)
// The sky alone can be met by a surface's own ray, so it alone shares its weight with one [NV: RTXDI FullSample RAB_LightSample.hlsli:35-38].
bool RAB_IsAnalyticLightSample(RAB_LightSample light_sample) { return light_sample.light != SKY_LIGHT; }
// (Asked for a light that a surface's ray met: never here, RAB_TraceRayForLocalLight.)
void RAB_GetLightDirDistance(RAB_Surface surface, RAB_LightSample light_sample, out float3 direction, out float light_distance) {
  direction = light_sample.direction;
  light_distance = sky_range;
}
// The surface's own lobe: the matte one, as the module's rays have it for the sky (rt_rtxdi_pt_bridge.hlsli) and as the target below.
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md RAB_SurfaceEvaluateBrdfPdf, RAB_SurfaceImportanceSampleBrdf.
// On a sheet it stands on both sides, each with its share, draw and density [NV: RTXPT 303b408 RtxdiApplicationBridge.hlsli:496-513, BxDF.hlsli:891-898].
// [OURS OP-586: a draw from behind is a sample too: theirs returns that it is none, the library then counts it without light
// (DI\InitialSampling.hlsli:522, :565-569), and a sheet would lose its sky from behind.] The coin after the two numbers, so a solid's numbers stay.
float RAB_SurfaceEvaluateBrdfPdf(RAB_Surface surface, float3 direction) { return SideCosine(surface.normal, direction, surface.transmittance) * (1.f / 3.14159265f); }
static DrawnFace di_ray_face;  // its triangle, on the side that ray leaves by
static float3 di_drawn_start;  // where the last drawn direction's ray, the sky's, leaves from: the library asks RAB_TraceRayForLocalLight from the surface's one place
bool RAB_SurfaceImportanceSampleBrdf(RAB_Surface surface, inout RTXDI_RandomSamplerState rng, out float3 direction) {
  const float u = RTXDI_GetNextRandom(rng);
  const float v = RTXDI_GetNextRandom(rng);
  const bool behind = surface.transmittance > 0.f && RTXDI_GetNextRandom(rng) < surface.transmittance;
  direction = CosineDirection(behind ? -surface.normal : surface.normal, u, v);
  di_drawn_start = DiStartToward(surface, direction, true);
  di_ray_face = FaceToward(surface.face, surface.normal, direction, surface.transmittance);
  return behind || dot(surface.normal, direction) > 0.f;
}
// The sky's light that arrives at `surface` along `direction`, x the cosine / pi: read as the paths read it (rt_sky.hlsli), its scale the
// receiver's own (on a sheet that side's), so never kept with a sample.
float3 SkyArriving(RAB_Surface surface, float3 direction) {
  if (UnderFace(FaceToward(surface.face, surface.normal, direction, surface.transmittance), direction)) return 0.f;
  return SkyLight(direction, KeptShade(), 0.f) * SkyCalibration((dot(surface.normal, direction) < 0.f) ? -surface.normal : surface.normal) * RAB_SurfaceEvaluateBrdfPdf(surface, direction);
}
#else
bool RAB_IsAnalyticLightSample(RAB_LightSample light_sample) { return true; }
void RAB_GetLightDirDistance(RAB_Surface surface, RAB_LightSample light_sample, out float3 direction, out float light_distance) {
  direction = 0.f;
  light_distance = 0.f;
}
float RAB_SurfaceEvaluateBrdfPdf(RAB_Surface surface, float3 direction) { return 0.f; }
bool RAB_SurfaceImportanceSampleBrdf(RAB_Surface surface, inout RTXDI_RandomSamplerState rng, out float3 direction) {
  direction = 0.f;
  return false;
}
#endif
#if defined(PATH_DI)
// RTXDI's target: the light's game light's luminance (on a matte colour of 0.2 at least) where the surface's tile lists it (`members`), else 0 (an unlisted
// light keeps the game's unshadowed light); NaN and negative 0. With LIGHTS_ALL every torch of the list is the pick's to light.
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:148 RAB_GetLightSampleTargetPdfForSurface.
float RAB_GetLightSampleTargetPdfForSurface(RAB_LightSample light_sample, RAB_Surface surface) {
  if (light_sample.light == RTXDI_InvalidLightIndex) return 0.f;
#if defined(LAST_SCENE_PASS)
  if (light_sample.moved) surface = DiMovedSurface(surface);  // the target
#endif
  // The matte colour counts as at least 0.2 a channel, in this target alone: the shading takes the real one [NV: RTX Remix
  // RtxdiApplicationBridge.slangh:879, for its lamps and its sun]. The reuse weighs each pixel by its target (pi / piSum), so on dark ground
  // the texture alone made noise out of even light. slm's matte colour is its base colour squared x (1 - reflectance), and Remix's least value
  // counts behind the metal's part (brdf.slangh:49-52, opaque_surface_material_interaction.slangh:1061): the base colour that gives 0.2 behind it,
  // up to a reflectance of 0.8; over that a white one, the most the texel holds.
  // [OURS OP-673: the sky too. Remix has none in this memory, RTXDI FullSample has it with the real colour; every light needs one scale (its
  // RAB_LightSampling.hlsli:76-77). And light through cloth, which has a colour of its own in Remix.]
  // Not taken: Remix's least roughness of 0.0009 (:880-881): the game's shine is spread over a light half a degree wide, a real torch's has 0.0016.
  const uint least = ((surface.texel.w & 0xFFu) == TW_POINT_LIGHT_SLM)
                         ? (uint)ceil(255.f * saturate(sqrt(0.2f / (1.f - (float)(surface.texel.y >> 24u) / 255.f)))) : 51u;
  surface.texel.y = max(surface.texel.y & 0xFFu, least) | max(surface.texel.y & 0xFF00u, least << 8u) | max(surface.texel.y & 0xFF0000u, least << 16u)
                    | (surface.texel.y & 0xFF000000u);
  if (light_sample.light == SUN_LIGHT) {
    // What the game's sun shader adds with the whole sun, by its own unscaled colour and the way the light travels
    // (tw_sun_light.hlsli SunLightWeight).
    const DiSun given = DiSunOf(light_sample.last);
    if (given.toward.w == 0.f || !(given.light.w > 0.f)) return 0.f;
#if defined(CONTROL_DI_SUN_UNDIVIDED)
    const float3 colour = given.light.rgb;  // tests only: must fail A-6
#else
    const float3 colour = given.light.rgb / given.light.w;
#endif
    uint4 texel = surface.texel;
    texel.x ^= surface.turned;  // the game multiplies the sun with its own normal
    return SunLightWeight(DiLightSurface(texel, surface.position), -given.toward.xyz, colour, sun[uint2(1, 0)].xyz, given.light.w,
                          ((di_flags & DI_SUN_SHEETS) != 0u) ? surface.transmittance : 0.f);
  }
  if (light_sample.light == SKY_LIGHT) {
    // What the pixel shows of it: the matte colour is the one its bounce is multiplied with, and di_sky goes into that.
    const float shown = Luminance(TwPointLightMatteColour(DiLightSurface(surface.texel, surface.position)) * SkyArriving(surface, light_sample.direction))
                        / light_sample.solid_angle_pdf;
    return (shown > 0.f && isfinite(shown)) ? shown : 0.f;
  }
#if defined(LATE_SURFACE) && !defined(CONTROL_LATE_BEHIND_ITSELF)
  // A light behind the triangle [NV: RTXDI FullSample RAB_Surface.hlsli:230]. The ground needs no such line, its own body blocks the
  // ray: a late surface stands in none. (A neighbour on the ground has no plane here: without the first question its picks' chances were 0.)
  if (any(surface.plane != 0.f) && dot(surface.plane, light_sample.position - surface.position) <= 0.f) return 0.f;
#endif
  // dev: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:148: target 0 for a light the tile does not list; such a
  // light keeps the game's unshadowed light. The tiles list this trace's lights: one of the last trace's by its place here.
  if ((lights_in_bounce & LIGHTS_ALL) == 0u) {
    const uint listed = light_sample.last ? OtherListed(light_sample.light, false) : light_sample.light;
    if (listed >= 128u || SetBit(surface.members, listed) == 0u) return 0.f;
  }
  // No light from under a solid's drawn triangle [NV: RTXDI FullSample RAB_Surface.hlsli:230]; the sun, above, has no such rule (rt_camera.hlsli PixelSunStart).
  if (UnderLitFace(DiFace(surface, light_sample), normalize(light_sample.position - surface.origin))) return 0.f;
  float target;
  if (surface.face.plant && UnderTriangle(surface.face, light_sample.position - surface.origin)) {  // the matt light alone, as rt_di_shade's
    float3 matte, shine;
    DiLight(surface.texel, surface.position, DiLightOf(light_sample.light, light_sample.last), light_sample.position, matte, shine);
    target = Luminance(matte * TwPointLightMatteColour(DiLightSurface(surface.texel, surface.position)));
  } else {
    target = Luminance(DiLight(surface.texel, surface.position, DiLightOf(light_sample.light, light_sample.last), light_sample.position));
  }
  // guard inert: a NaN target, only from a non-finite colour the addon sends (inf x 0): at d = 0 DiLight is 0, not NaN
  // (its NaN direction meets max / saturate, which return the other operand / 0:
  // spec:dxspecs@ba0b51c:d3d/archive/D3D11_3_FunctionalSpec.htm:442, :28865); proof pdf_1127-W4-7 (W4 part 7 passes
  // with and without it); trace W4 part 7.
  return (target > 0.f) ? target : 0.f;
}
#else
float RAB_GetLightSampleTargetPdfForSurface(RAB_LightSample light_sample, RAB_Surface surface) { return 0.f; }
#endif
#if defined(PATH_DI)
// Whether a surface's own ray meets something: never a light, for the torches are no triangles of the traced scene (FullSample's spheres are
// not met either, RAB_LightSample.hlsli:35). The conservative ray, as FullSample's (RAB_LightSampling.hlsli:170-215), no farther than the
// sky's own; from a drawn place by its triangle, elsewhere the origin is off the surface already: the drawn direction's side of it (di_drawn_start), not `origin`.
bool RAB_TraceRayForLocalLight(float3 origin, float3 direction, float t_min, float t_max, out uint light_index, out float2 uv) {
  light_index = RTXDI_InvalidLightIndex;
  uv = 0.f;
  return !DiVisible(di_drawn_start, di_drawn_start + direction * min(t_max, sky_range), di_ray_face);
}
float2 RAB_GetEnvironmentMapRandXYFromDir(float3 direction) { return EnvSquare(direction); }
// The chance with which the map's own try takes the texel of `direction`: its share of the whole map's importance; 1 without such a try, whose
// weight is 0 then [NV: RTXDI FullSample RAB_LightSampling.hlsli:28-49].
float RAB_EvaluateEnvironmentMapSamplingPdf(float3 direction) {
  return (di_settings.initialSamplingParams.environmentMapImportanceSampling != 0u) ? EnvPdf(direction) / SKY_TEXEL_DENSITY : 1.f;
}
#else
bool RAB_TraceRayForLocalLight(float3 origin, float3 direction, float t_min, float t_max, out uint light_index, out float2 uv) {
  light_index = RTXDI_InvalidLightIndex;
  uv = 0.f;
  return false;
}
float2 RAB_GetEnvironmentMapRandXYFromDir(float3 direction) { return 0.f; }
float RAB_EvaluateEnvironmentMapSamplingPdf(float3 direction) { return 0.f; }
#endif
float RAB_EvaluateLocalLightSourcePdf(uint light_index) { return 0.f; }
#if defined(PATH_DI)
// A ray from the surface to the sample's point of the light (DiVisible: alpha-tested, grass and smoke passed).
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:166 RAB_GetConservativeVisibility.
// The sun's is the solid ray in every pass: its exact ray is rt_di_shade's own.
bool RAB_GetConservativeVisibility(RAB_Surface surface, RAB_LightSample light_sample) {
  if (light_sample.light == SUN_LIGHT) return SunSeenConservative(surface.sun_origin, light_sample.direction, surface.face);
  return DiVisible(DiStart(surface, light_sample), light_sample.position, DiFace(surface, light_sample));
}
#else
bool RAB_GetConservativeVisibility(RAB_Surface surface, RAB_LightSample light_sample) { return true; }
#endif

#include "Rtxdi/DI/InitialSampling.hlsli"

// An RTXDI sampler (RTXDI's own steps inside one sampler): a hash of (pixel or slot, frame, pass), then a hash a draw
// [NV: RTXPT Rtxpt\RTXDI\RtxdiApplicationBridge.hlsli:250 over (pixel, pass, sample index), its generator without low
// discrepancy, Rtxpt\Shaders\PathTracer\Utils\StatelessSampleGenerators.hlsli:79, :92, :105]; the first hash Pcg4d, every
// helper pass's (rt_scene.hlsli Random), the draws RTXDI's own [NV: RTXDI-Library Utils\RandomSamplerState.hlsli:77, :85].
RTXDI_RandomSamplerState RabSampler(uint4 lanes) {
#if defined(NOISE_SEED_TERM)
  lanes.w ^= noise_seed * 0x9E3779B9u;  // a harness seed (lab builds; 0: the game's numbers), rt_scene.hlsli noise_seed
#endif
  return RTXDI_CreateRandomSamplerFromDirectSeed(Pcg4d(lanes).y, 0u);
}

// The whole list as RTXDI's local-light region (the presample's candidates, a surface outside the onion's picks).
RTXDI_LightBufferRegion RegirLights() {
  RTXDI_LightBufferRegion region = (RTXDI_LightBufferRegion)0;
  region.numLights = listed_lights;
  return region;
}
// The power tiles' part of regir_cells (rt_light_pdf.hlsl fills it; the cells follow, regir's risBufferOffset).
// src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/ImportanceSamplingContext.h:34 localLightRISBufferParams {1024, 128}.
RTXDI_RISBufferSegmentParameters RegirLightTiles() {
  RTXDI_RISBufferSegmentParameters tiles = (RTXDI_RISBufferSegmentParameters)0;
  tiles.tileSize = 1024u;
  tiles.tileCount = 128u;
  return tiles;
}
#if defined(PATH_DI) || defined(SKY_TILES)  // a function that a build never calls gives it other bytes too
// The sky's tiles, picks of its map's texels by their importance (rt_sky_tiles.hlsl): as many, between the power tiles and the cells.
// src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/ImportanceSamplingContext.h:35 environmentLightRISBufferParams {1024, 128},
// Source/ImportanceSamplingContext.cpp:51-56, :65 the order.
RTXDI_RISBufferSegmentParameters SkyTiles() {
  RTXDI_RISBufferSegmentParameters tiles = RegirLightTiles();
  tiles.bufferOffset = tiles.tileSize * tiles.tileCount;
  return tiles;
}
#endif

#if defined(LAST_SCENE_PASS) && defined(SMOKE_READ)
#error "the last trace's scene and the smoke share one root address: no pass reads both"
#endif

#if defined(PATH_DI)
// Every bias correction for both passes (RTXDI defaults it only in SpatialResampling.hlsli: without it the temporal
// pass compiles its 1/M normalization alone, dark where the last trace's reservoir could not produce this pixel's
// lights).
#define RTXDI_ALLOWED_BIAS_CORRECTION RTXDI_BIAS_CORRECTION_RAY_TRACED
// Path-Traced Torch Light's RAB (PT DI step 4c; the DI passes, rt_di_surface.hlsli before this file): RTXDI's DI
// reservoirs (two or three arrays, rt_di_surface.hlsli DI_*_ARRAY), its spatial neighbours' offsets (RTXDI's
// FillNeighborOffsetBuffer, as floats) and the two lights the shading writes (rt_di_shade).
RWStructuredBuffer<RTXDI_PackedDIReservoir> di_reservoirs : register(u80);
#define RTXDI_LIGHT_RESERVOIR_BUFFER di_reservoirs
RWBuffer<float2> di_offsets : register(u81);
#define RTXDI_DI_NEIGHBOR_OFFSETS_BUFFER di_offsets
RWTexture2D<float4> di_light[2] : register(u82);  // slm, skinlm: the game's two light models; no ambient occlusion on either
// Each DI pixel's ray origin from its position (rt_di_initial), this trace's at DiParity(), the last's at the other; w: where the draw gave its triangle
// minus how far that position is from the camera (AtDrawnPlace), else DiSkyStep with DI_SKY, else that distance (a late surface's neighbour asks it: never
// with DI_SKY, for the sky comes with the sun alone, and then the late torches take no neighbours: rt_d3d12.hpp Di).
RWTexture2D<float4> di_origin[2] : register(u84);

// One sheet seen from behind holds its front's normal: turned before the face rule [NV: RTXDI FullSample RasterizedGBuffer.hlsl:154, :159 with Donut
// utils.hlsli:141-146]. A plant keeps the game's.
void TurnToFace(inout RAB_Surface surface) {
  if (surface.face.plant || all(surface.face.normal == 0.f)) return;
  if (dot(NrdNormal(surface.normal, surface.face.normal, sun[uint2(1, 0)].xyz - surface.position), surface.normal) < 0.f) {
    surface.normal = -surface.normal;
    surface.texel.x ^= 0xFFFFFFu;  // the game's light reads it there; 255 - a byte is its opposite
    surface.turned ^= 0xFFFFFFu;
  }
}

// The DI pixel's surface at `pixel` (this trace's, or the last's: its position and light surface; this trace's camera
// [NV: RTXDI MinimalSample RAB_Surface.hlsli:86; RTX Remix RtxdiApplicationBridge.slangh:1026-1066; FullSample has the last one
// there: a panning camera's light moves by -0.01 % (+-0.04), by -0.16 % (+-0.09) at edges, R-2379] and tile members, a stated
// bias), else an empty one:
// off the screen, sky, no point-light model, or not a DI pixel in that trace (its light history's word not DI_PIXEL_WORD:
// its reservoirs were not written). Its rays start where that pixel's own rays started (di_origin, written by that trace's
// rt_di_initial): RTXDI's "visibility computed in the same way" for the spatial neighbours' bias rays as for the
// pixel's own (RtxdiApplicationBridge.md, RAB_GetConservativeVisibility; fa1_'s B1: they started toward the camera, never
// past a hidden shape).
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:73 RAB_GetGBufferSurface.
RAB_Surface RAB_GetGBufferSurface(int2 pixel, bool previous) {
  RAB_Surface surface = (RAB_Surface)0;
  // (No DI surface without the game's HDR state: an exact pixel's history word can be DI_PIXEL_WORD then.)
  if (any(pixel < 0) || pixel.x >= (int)width || pixel.y >= (int)height || !DiShadedFrame()) return surface;
  const uint2 at = uint2(pixel);
  const float4 position = previous ? LastTracePosition(at) : positions[at];
  if (!(position.w > 0.f) || light_history[previous ? 1u - DiParity() : DiParity()][at] != DI_PIXEL_WORD) return surface;
  const uint4 texel = previous ? light_surface_previous[at] : light_surface[at];
  const uint model = texel.w & 0xFFu;
  const float3 normal = float3(texel.x & 0xFFu, (texel.x >> 8u) & 0xFFu, (texel.x >> 16u) & 0xFFu) * (2.f / 255.f) - 1.f;
  // ours: a zero normal (no light surface written there) is no surface, as a model the light shaders do not light.
  if ((model != TW_POINT_LIGHT_SLM && model != TW_POINT_LIGHT_SKIN) || !(dot(normal, normal) > 9.99895e-7f)) return surface;
#if defined(LATE_SURFACE)
  // Only the surface that the picks were made on [NV: RTXDI FullSample's G-buffer stays as it was until the second surfaces are shaded]: a
  // reflections request between puts the water's places over those of the bed below, whose picks and material these are. The bound: two
  // steps of the half float.
  if (!(abs(abs(di_origin[DiParity()][at].w) - position.w) <= position.w * (1.f / 512.f))) return surface;
#endif
  surface.normal = normalize(normal);
  const float4 kept_start = di_origin[previous ? 1u - DiParity() : DiParity()][at];
  surface.origin = position.xyz + kept_start.xyz;
  const bool at_place = AtDrawnPlace(kept_start, position);
  if (at_place) {
    if (previous) {
      surface.face = LastTraceFace(pixel);
      // A place whose triangle was not kept (the first frame, a skipped one) is no last surface: one frame of history less.
      if (all(surface.face.normal == 0.f)) return (RAB_Surface)0;
    } else {
      surface.face = DrawnFaceOf(geo_normals[pixel], pixel, 0u);
    }
    surface.face.lift = LiftOf(uint2(at), previous, surface.face, kept_start.xyz);
  } else if (!previous) {
    surface.face.soldier = DrawnFaceOf(geo_normals[pixel], pixel, 0u).soldier;  // he has no normal, so his start is a finished one
  }
  if ((di_flags & DI_SUN) != 0u) surface.sun_origin = position.xyz + di_sun_origin[previous ? 1u - DiParity() : DiParity()][at].xyz;
  if ((di_flags & DI_SKY) != 0u) {
    surface.sky_origin = surface.origin;
    if (!at_place) {
      surface.sky_origin = DiSkyStart(position.xyz, surface.normal, kept_start.w, (previous && any(di_last_eye != 0.f)) ? di_last_eye : sun[uint2(1, 0)].xyz,
                                      surface.origin);
    }
  }
  surface.position = position.xyz;
  surface.depth = position.w;
  // src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:103 RAB_GetSurfaceLinearDepth (motion .z must be this depth's
  // change): the view Z of the camera that saw the surface, as DiMotion's .z (review pdi4cr_ S2: the camera distance
  // against a view Z change).
  surface.view_depth = (previous ? ClipOf(position.xyz, previous_view_projection).w : ClipOf(position.xyz, view_projection).w);
  surface.texel = texel;
  surface.transmittance = LightSurfaceThrough(texel);
  surface.members = di_members[at >> 3u];
  TurnToFace(surface);
  return surface;
}

// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:85 RAB_IsSurfaceValid,
// spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:103 RAB_GetSurfaceLinearDepth.
RAB_Surface RAB_EmptySurface() { return (RAB_Surface)0; }
bool RAB_IsSurfaceValid(RAB_Surface surface) { return surface.depth > 0.f; }
float3 RAB_GetSurfaceNormal(RAB_Surface surface) { return surface.normal; }
float RAB_GetSurfaceLinearDepth(RAB_Surface surface) { return surface.view_depth; }

// Alike for spatial reuse [NV: RTXPT Rtxpt\RTXDI\RtxdiApplicationBridge.hlsli:719-739: the roughness within half the
// larger one, the specular reflectance's and the albedo's luminance within 0.25]. [OURS: the same light model too, the
// game's two are two BRDFs; RTXPT's own first test is its path's plane (:725), a pixel has one here.]
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:257 RAB_AreMaterialsSimilar.
struct RAB_Material {
  uint model;
  float roughness;  // GlossRoughness
  float specular;   // the luminance of its specular reflectance
  float albedo;     // the luminance of its diffuse albedo
};
RAB_Material RAB_GetMaterial(RAB_Surface surface) {
  RAB_Material material;
  material.model = surface.texel.w & 0xFFu;
  material.roughness = GlossRoughness((float)(surface.texel.x >> 24u) / 255.f);
  // tw_point_light.hlsli's reads: slm's albedo squared, its reflectance times the specular colour; skin's both as they are.
  const float4 channel_2 = float4(surface.texel.y & 0xFFu, (surface.texel.y >> 8u) & 0xFFu, (surface.texel.y >> 16u) & 0xFFu, surface.texel.y >> 24u) / 255.f;
  material.specular = channel_2.w;
  material.albedo = Luminance(channel_2.rgb);
  if (material.model == TW_POINT_LIGHT_SLM) {
    material.specular *= Luminance(float3(surface.texel.z & 0xFFu, (surface.texel.z >> 8u) & 0xFFu, (surface.texel.z >> 16u) & 0xFFu) / 255.f);
    material.albedo = Luminance(channel_2.rgb * channel_2.rgb);
  }
  return material;
}
bool RAB_AreMaterialsSimilar(RAB_Material a, RAB_Material b) {
  return a.model == b.model && RTXDI_CompareRelativeDifference(a.roughness, b.roughness, 0.5f)
         && abs(a.specular - b.specular) <= 0.25f && abs(a.albedo - b.albedo) <= 0.25f;
}

// A neighbour past the picture's edge is the one mirrored at that edge (as rt_pt_common.hlsli's), so no edge pixel is taken by
// every pixel near it ("prevents the spread of colorful blobs from screen edges").
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_SpatialHelpers.hlsli:20-33.
int2 RAB_ClampSamplePositionIntoView(int2 pixel, bool previous) {
  const int2 size = int2(width, height);
  pixel = select(pixel < 0, -pixel, pixel);
  return select(pixel >= size, 2 * size - pixel - 1, pixel);
}

// This trace's light index as the last trace's or back (light_maps); -1: none.
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:139, :141 RAB_TranslateLightIndex; [NV: RTXDI FullSample
// RtxdiApplicationBridge\RAB_LightInfo.hlsli:50 one read of the frame's index map].
int RAB_TranslateLightIndex(uint index, bool current_to_previous) {
  if (index == SUN_LIGHT) return ((di_flags & DI_SUN) != 0u) ? (int)SUN_LIGHT : -1;  // the one sun, the same in every trace
  if (index == SKY_LIGHT) return ((di_flags & (current_to_previous ? DI_SKY_LAST : DI_SKY)) != 0u) ? (int)SKY_LIGHT : -1;  // and the one sky
  return (int)OtherListed(index, current_to_previous);  // NO_LISTED_LIGHT is -1
}

// The temporal pass's bias ray: from the history's surface (its own stored ray origin) toward the sample.
// - DI_LAST_SCENE: in the last trace's scene, for every surface, moving or not: RTXDI's first choice [NV: RTXDI FullSample
//   RtxdiApplicationBridge\RAB_VisibilityTest.hlsli:71-77; RTX Remix with its kept scene,
//   shaders\rtx\algorithm\rtxdi\RtxdiApplicationBridge.slangh:1026-1050].
// - Else in this trace's scene [NV: RTX Remix without the kept scene, the same function], a still surface from its last place, one
//   that moved from this trace's, as its light sample and its target (DiMovedSurface): at its last place its own body now
//   blocks the ray, and a sunlit body that comes toward the sun would flicker between 0 and 5 times its light (test/tw_rt_di part 28).
// The ray and the history's length are one pair: DiTemporalParameters.
// - The sun's ray asks the same scene; cloth and swaying leaves, not opaque in either, let it pass (SunSeenConservative).
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:174 RAB_GetTemporalConservativeVisibility.
bool RAB_GetTemporalConservativeVisibility(RAB_Surface current, RAB_Surface previous, RAB_LightSample light_sample) {
#if defined(CONTROL_DI_BIAS_RAY_CURRENT)
  // Tests only: from the current surface [NV: RTXPT Rtxpt\RTXDI\RtxdiApplicationBridge.hlsli:703-712, "transient bias"]: a
  // history pixel's own shadow is not asked for, 1-2 % of the light lost where a light is shadowed (R-2379).
  if (light_sample.light == SUN_LIGHT) return SunSeenConservative(current.sun_origin, light_sample.direction, current.face);
  return DiVisible(DiStart(current, light_sample), light_sample.position, DiFace(current, light_sample));
#elif defined(LAST_SCENE_PASS)
  const bool last_scene = (di_flags & DI_LAST_SCENE) != 0u;
  const bool last_place = !light_sample.moved;
  DrawnFace face = DiFace(DiMovedSurface(previous), light_sample);
  if (last_place) face = DiFace(previous, light_sample);
  if (light_sample.light == SUN_LIGHT) return SunSeenConservative(last_place ? previous.sun_origin : current.sun_origin, light_sample.direction, face, last_scene);
  // (current's own origin, or on a sheet the side the moved history's target took the light from.)
  return DiVisible(last_place ? DiStart(previous, light_sample) : DiStart(DiMovedSurface(previous), light_sample), light_sample.position, face, last_scene);
#else
  if (light_sample.light == SUN_LIGHT) return SunSeenConservative(previous.sun_origin, light_sample.direction, previous.face);
  return DiVisible(DiStart(previous, light_sample), light_sample.position, DiFace(previous, light_sample));
#endif
}

#include "Rtxdi/DI/ReservoirStorage.hlsli"

// src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/RtxdiUtils.h:34 the host's reservoir layout
// (CalculateReservoirBufferParameters) and spec:rtxdi-lib@b67f61c:Source/ReSTIRDI.cpp:133 the neighbour offsets' mask,
// from b2.
RTXDI_ReservoirBufferParameters DiReservoirParameters() {
  RTXDI_ReservoirBufferParameters parameters = (RTXDI_ReservoirBufferParameters)0;
  parameters.reservoirBlockRowPitch = di_block_row_pitch;
  parameters.reservoirArrayPitch = di_array_pitch;
  return parameters;
}
RTXDI_RuntimeParameters DiRuntimeParameters() {
  RTXDI_RuntimeParameters parameters = (RTXDI_RuntimeParameters)0;
  parameters.neighborOffsetMask = di_offset_mask;
  parameters.frameIndex = frame;
  return parameters;
}
// The temporal reuse's settings (rt_di_temporal) at a pixel: the host's block (rt_di_settings.hpp)
// and the two rules of RTX Remix's that NVIDIA's block has no field for (DI_HISTORY_REMIX). The history's length goes with the
// bias ray (RAB_GetTemporalConservativeVisibility); NVIDIA's pairs:
// - RTX Remix's without the kept scene (HISTORY_R): 4 frames, the history's surface in this trace's scene. Remix drops the last frame's
//   scene only under Ray Reconstruction with a bounce other than ReSTIR GI (rtx_options.h:652-654); else 4 frames in the last frame's
//   scene (HISTORY_F4).
// - RTXDI FullSample's (HISTORY_F20; runs with R-2520's scene alone): 20 frames, the ray in the last frame's scene (LightingPasses.h:81
//   enablePrevTLAS; the library's default, ReSTIRDI.cpp:56), so no trail behind a moving shadow. Its direct pass sets that
//   scene but does not run the ray: its DI\TemporalResampling.hlsl never defines RTXDI_ALLOWED_BIAS_CORRECTION (RTXDI
//   MinimalSample's does, TemporalResampling.hlsl:16).
// - RTXPT's: 20 frames (RtxdiApplicationSettings.cpp:34), this pixel's surface in this trace's scene ("transient bias",
//   RtxdiApplicationBridge.hlsli:701-712).
// Ground a moving shadow left 0 / 8 / 24 frames ago is 31 / 7 / 1 % too dark with this one, 45 / 31 / 16 % with 20 frames
// and the same ray (R-2379 D-6). Where every torch was blocked, the temporal pass alone has 1 - (4 / 5)^(n + 1) of the light
// back after n frames (tw_rt_di 4, 19).
// The history's two tests are Remix's too (tw_rt_di 23): the depth within 1 % over the cosine between the view and the
// surface's own plane, 100 % at most, and the shading normals within 0.8. [OURS: the plane from the depth where it has one,
// not from `surface.normal` (the game's shading normal): the G-buffer holds no triangle normal, Remix's; the depth along the view
// (RAB_GetSurfaceLinearDepth, the motion's unit), Remix's the hit distance: both grow alike along a tilted plane]
// src: spec:dxvk-remix@a437ee8:src/dxvk/shaders/rtx/pass/rtxdi/rtxdi_temporal_reuse.comp.slang:90 (the cosine), :109-110.
// src: spec:rtxdi-lib@b67f61c:Source/ReSTIRDI.cpp:53 GetDefaultReSTIRDITemporalResamplingParams (permutation on,
// at every pixel as RTXPT's Rtxpt\RTXDI\TemporalResampling.hlsl:46-51, whose test for thin, detailed surfaces is commented
// out; Remix's Ray Reconstruction preset too, rtx_options.cpp:285).
// The history of a surface that the last camera saw flatter is dropped by chance [NV: RTX Remix
// shaders\rtx\algorithm\rtxdi\RtxdiApplicationBridge.slangh:995-1023, on by default (rtx_rtxdi_rayquery.h:81)]: a length of 0
// counts the old sample 0 times. Its place counts as still, where Remix takes the surface's own last one (prevVirtualWorldPosition): DiMotion
// has the way to it, the last view's inverse is not here (R-2381).
// Not taken from Remix: its search of eight looks within 5 pixels, each permuted (RTXDI's nine within 4, the first permuted, stand in NVIDIA's
// unmodified function); a reservoir the final ray finds blocked thrown out (integrator_direct.slangh:536-544: only right where every
// ray sees the same things, rt_di_presets.hpp drop_blocked_light); the last frame's best light a candidate more (rtx_rtxdi_rayquery.h:55);
// spatial radius 30, two neighbours after a disocclusion too (rtx_options.cpp:289); no boiling filter (:307): the first pick and the
// neighbours are FullSample's set, whole.
// Not taken from FullSample: its final ray's answer kept in the reservoir (ShadingHelpers.hlsli:95), which only sets with
// reuse_final_ray or skip_fresh_history_ray read (none runs); the history pick's place for its denoisers' confidence
// (TemporalResampling.hlsl:82): rt_di_gradient.hlsl's blocks lie on the last picture's pixels and look nothing up.
// `rng`: the pass's own, one number of it drawn where the rule for a turned surface runs.
RTXDI_DITemporalResamplingParameters DiTemporalParameters(uint2 pixel, RAB_Surface surface, inout RTXDI_RandomSamplerState rng) {
  RTXDI_DITemporalResamplingParameters parameters = di_settings.temporalResamplingParams;
  if ((di_flags & DI_HISTORY_REMIX) == 0u) return parameters;
  const float3 eye = sun[uint2(1, 0)].xyz;
  const float3 view = normalize(surface.position - eye);
  // The drawn triangle's own normal, as Remix's test has it (rtxdi_temporal_reuse.comp.slang:90). Without one:
  // [OURS: at a spear, a blade or a helmet's edge both neighbours on an axis belong to other things and the depth has no
  // plane: its "normal" stands across the view and the test lets everything pass (4 % of a battle's surfaces); there the
  // light surface's normal, the nearest to Remix's triangle normal]
  const int2 at = int2(pixel);
  float3 geometry_normal;
  if (!FaceNormal(at, geometry_normal)) {
    const Neighbours neighbours = LoadNeighbours(at);
    const float4 gaps = abs(float4(neighbours.left.w, neighbours.right.w, neighbours.above.w, neighbours.below.w) - surface.depth);
    const bool plane = max(min(gaps.x, gaps.y), min(gaps.z, gaps.w)) <= 0.02f * surface.depth;
    geometry_normal = plane ? SurfaceNormalOf(at, float4(surface.position, surface.depth), neighbours) : surface.normal;
  }
  parameters.depthThreshold /= max(abs(dot(view, geometry_normal)), 0.01f);
  if ((di_flags & DI_NO_TURNING) == 0u && any(di_last_eye != 0.f)) {
    const float now = sqrt(saturate(-dot(view, geometry_normal)));
    const float before = sqrt(saturate(dot(normalize(di_last_eye - surface.position), geometry_normal)));
    if (RTXDI_GetNextRandom(rng) < min(0.5f, 20.f * (now - before))) parameters.maxHistoryLength = 0u;
  }
  return parameters;
}
// The spatial reuse's (rt_di_spatial): the host's block (rt_di_settings.hpp; no neighbour at all
// with DI_NO_SPATIAL). The offsets' mode is the one di_offsets was filled with (rt_d3d12.hpp FillNeighborOffsetBuffer): the
// stratified one, which takes even counts alone [NV: RTXDI ChangeLog.md:9, :35; FullSample makes its presets' 1 a 2 with it,
// UserInterface.cpp:66-71]. discountNaiveSamples stays the library's default, 0, not RTXPT's 1 (RtxdiApplicationSettings.cpp:61):
// with the ray-traced bias correction the library leaves a naive neighbour's light out but counts its M
// (DI\SpatialResampling.hlsli:249, :258, :290, :326), so the first two frames without a history come out at 1 / 9 to 1 / 4 of
// their light and the history carries that on (R-2379: with 20 frames of it the first 56 frames 23 % too dark).
RTXDI_DISpatialResamplingParameters DiSpatialParameters() {
  RTXDI_DISpatialResamplingParameters parameters = di_settings.spatialResamplingParams;
  // Tests only: DI_OFFSETS_LOW_DISCREPANCY (with the plain table in rt_d3d12.hpp) RTXPT's one neighbour [NV:
  // RtxdiApplicationSettings.cpp:56, RtxdiResources.cpp:164], CONTROL_DI_TARGET_HISTORY_0 the library's default (ReSTIRDI.cpp:86,
  // no boost), CONTROL_DI_TARGET_HISTORY_20 the library's history (every pixel boosted: none here is ever that old),
  // CONTROL_DI_DISCOUNT_NAIVE RTXPT's discountNaiveSamples.
#if defined(DI_OFFSETS_LOW_DISCREPANCY)
  parameters.numSamples = min(parameters.numSamples, 1u);
  parameters.neighborOffsetSamplingMode = RTXDI_DI_NEIGHBOR_OFFSET_SAMPLING_MODE_LOW_DISCREPANCY;
#endif
#if defined(CONTROL_DI_TARGET_HISTORY_0)
  parameters.targetHistoryLength = 0u;
#elif defined(CONTROL_DI_TARGET_HISTORY_20)
  parameters.targetHistoryLength = 20u;
#endif
#if defined(CONTROL_DI_DISCOUNT_NAIVE)
  parameters.discountNaiveSamples = 1u;
#endif
  return parameters;
}
// xy: pixels to where each pixel was last frame, without the jitter (DI_OBJECT_MOTION); z: last frame's view depth less this one's (DI_OBJECT_DEPTH).
Texture2D<float4> render_motion : register(t16);
// The motion of a pixel's surface since the last trace in render pixels (x right, y down) and its depth's change (0: behind the last
// camera): the game's, the objects' own in it, which NVIDIA's reuse takes. The camera's alone, or its change of depth, where the DI
// request has none: both cameras' own places of the point, each without its jitter. Not taken from the pixel: that holds this picture's
// jitter, which Attila's rows do not (rt_camera.hlsli jitter_words).
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/GBufferHelpers.hlsli:31-59 GetMotionVector; the same sum by two matrices
// without offset [NV: RTXPT Rtxpt\Shaders\SampleConstantBuffer.h:116-132 ComputeMotionVector].
float3 DiMotion(uint2 pixel, RAB_Surface surface) {
  const float3 shared_motion = render_motion[pixel].xyz;
  const float last_depth = ((di_flags & DI_OBJECT_DEPTH) != 0u) ? (surface.view_depth + shared_motion.z) : ClipOf(surface.position, previous_view_projection).w;
  // Behind the last camera no motion, as GetMotionVector's; the fallback finds it.
  if (!(last_depth > 0.f)) return 0.f;
  const float2 moved = ((di_flags & DI_OBJECT_MOTION) != 0u)
                           ? shared_motion.xy
                           : UnshearedScreen(surface.position, previous_view_projection) - UnshearedScreen(surface.position, view_projection);
  return float3(moved, last_depth - surface.view_depth);
}

#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RTXDI_BRIDGE_HLSLI_
