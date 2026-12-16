/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// RTXDI ReSTIR PT's application bridge (RAB) over the helper's path tracer (unified PT U9-0, b_u3d_1215 3.1): the RAB_*
// types and functions NVIDIA's RTXDI-Library 3.2 ReSTIR PT module calls (Include\Rtxdi\PT; NVIDIA RTX SDKs License;
// build.ps1 compiles its headers from the unmodified copy in build\downloads\rtxdi: not part of this file; the helper's
// notices, credits.hpp, carry NVIDIA's sentence). This software contains source code provided by NVIDIA Corporation.
// src: spec:rtxdi@fdbd9b3:Doc/RestirPT.md:27-82 (RAB_PathTrace and the path tracer context's calls),
// spec:rtxdi@fdbd9b3:Doc/ShaderAPI-RestirPT.md:85-90 (the bridge contract); the bridge's layout and loop as RTXDI
// FullSample's RtxdiApplicationBridge\PathTracer\RAB_PathTracer.hlsli:499-559 (RAB_PathTrace), written for our scene,
// not copied.
// [OURS] 22: the path tracer inside RAB_PathTrace is the helper's (rt_path.hlsli PathRadiance's per-vertex rules:
// TRACE_SURFACE, HitLight's screen / previous-frame / radiance-cache light, SHaRC, UnseenLight's sun and torch light,
// the sky, the leaves' and cloth's pass-through, ContactShade, the radiance cache's add), not FullSample's PathTracer\;
// the SDK leaves the path tracer to the application (spec:rtxdi@fdbd9b3:Doc/ShaderAPI-RestirPT.md:87). FullSample's
// Medium path-tracer fields and ours (b_u3d_1215 3.1's table):
//  - Russian roulette (FullSample on, 0.8) and its minimum throughput (0.05): none, as PathRadiance (a throughput floor
//    cuts paths: biased, and K1's a = 0.5, N = 7 tail sits below 0.05).
//  - mirror bounce budget (4): none needed: the paths' surfaces are all diffuse (no delta lobe).
//  - light sampling MIS: the lights are analytic (sun, b4's point lights: never hit by a ray, NEE weight 1,
//    FullSample RAB_MISCallbacks.hlsli:33-35); the screen's light and the sky have no NEE counterpart (weight 1).
//  - emissive hit and sky miss on the secondary hit (FullSample off: its DI owns them): on, the screen's light and
//    Path-Traced Ambient's sky are the GI stream's own light (PT DI shades only the primary surface's torches).
//  - NEE's local lights (FullSample Medium: Power_RIS, 4 samples, UserInterface.cpp:391-394): TorchLight's pick
//    (TORCH_REGIR's cell, TORCH_CANDIDATES streamed by what each gives; else LocalLights' two picks among the first
//    32), plus the sun (SunLit), as PathRadiance's UnseenLight.
// [OURS] 31 (temporary copy; U9-0, R-1865 review M4): RAB_PathTrace below repeats PathRadiance's per-vertex rules (sky,
// HitLight / SHaRC gate, tail, CacheAdd) and the pick loops of LocalLight and TorchLight instead of calling them.
// Reason: the context needs its Record* calls between PathRadiance's steps (a vertex, its NEE candidates, its emission,
// each with its pdf), and PathRadiance has no entry points for them yet; R-1815 and R-938 both edit that region of
// rt_path.hlsli, so the factoring into shared pieces (torch pick, local-light pick, sky term, HitLight gate) waits for
// U9-0's rebase onto them (HANDOFF line, coordinator). Until then any change to those rules in rt_path.hlsli must be
// made here too; K-U9-0's equivalence cells (the bridge's K stream against rt_path_probe_unified at probe kinds 8 and
// 10) guard the copy. Ends at the factoring commit, which U9-0's merge needs.
// Path length (the unit rule, [OURS] 25): RTXDI counts the primary surface as vertex 1, a path's surfaces from 2
// (PathTracerState.hlsli:158) and a light sample as a vertex of its own (InitialSamplingPathTracerContext.hlsli:200-203);
// the depth convention and its counts at PT_MAX_BOUNCE_DEPTH below.
// Included instead of rt_path.hlsli (it includes rt_path.hlsli itself): PT DI's bridge (rt_rtxdi_bridge.hlsli, through
// rt_path.hlsli's PATH_REGIR) keeps its bytes and its RAB_Surface / RAB_LightSample, renamed here for this translation
// unit only (their ReGIR is the torch light's pick below); ReSTIR PT takes the PT types below, its own overloads beside
// PT DI's, so the three functions PT DI keeps as stubs (RAB_LightSampleSolidAnglePdf, RAB_SurfaceEvaluateBrdfPdf,
// RAB_SurfaceImportanceSampleBrdf) have real bodies for ReSTIR PT's types. RAB_LightInfo, RAB_LoadLightInfo and
// RegirLights are PT DI's, shared.
// The includer defines RTXDI_PT_DUPLICATION_MAP (the map's texture) for RAB_GetDuplicationMapCount and compiles with
// -enable-16bit-types (the module's uint16_t).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RTXDI_PT_BRIDGE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RTXDI_PT_BRIDGE_HLSLI_

#if defined(SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PATH_HLSLI_)
#error "rt_rtxdi_pt_bridge.hlsli includes rt_path.hlsli itself (PT DI's RAB types renamed around it)"
#endif
#if !defined(PATH_REGIR) || defined(PATH_DI) || defined(REUSE_RTXDI)
#error "ReSTIR PT's bridge needs RTXDI (PATH_REGIR) and no other RAB_Surface (PATH_DI, REUSE_RTXDI)"
#endif

// The PT bodies (b_u3d_1215 3.1; the three PT DI keeps as stubs among them) only in the unified mode's builds: PT DI's
// headers keep their bytes.
#if defined(UNIFIED_PT)

#define RAB_Surface RabRegirSurface
#define RAB_LightSample RabRegirLightSample
#define RAB_EmptyLightSample RabRegirEmptyLightSample
#include "./rt_path.hlsli"
#undef RAB_Surface
#undef RAB_LightSample
#undef RAB_EmptyLightSample
#include "./rt_light_tiles.hlsli"  // LIGHT_PREVIOUS_WORDS / _BYTE, NO_LIGHT (RAB_TranslateLightIndex)

// b4's point lights (RT_ALL_LIGHTS): indices 0-127; the sun's index just past them.
static const uint PT_POINT_LIGHTS = 128u;
static const uint PT_SUN_LIGHT = PT_POINT_LIGHTS;
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/PolymorphicLight.hlsli:21 (DISTANT_LIGHT_DISTANCE 1e7): where a
// sky or sun sample's vertex stands.
#define RAB_DISTANT_LIGHT_DISTANCE 1.0e7f
// The module's maxBounceDepth by the unit rule ([OURS] 25): the lab kernel's (and later the host's) one source. The
// depth convention, stated here only: for PATH_BOUNCES b (the player's Bounces; PROBE_REFERENCE_BOUNCES 6 for the
// reference kinds) a path from the primary surface (RTXDI depth 1) meets b + 1 surfaces past it (depths 2 .. b + 2,
// PathRadiance's vertices 0 .. b), each with its NEE (the last one's light vertex at path length b + 3 =
// maxBounceDepth) and the last one's open shade as its tail, no ray past it. The furnace counts those b + 1 surfaces:
// K1's N = b + 1 (k1h: b 3, N 4; k1h7: 6, 7). RTXPT's count for the same paths (PathTracer.hlsli:36-41: a path stops
// once its diffuse bounces pass DiffuseBounceCount; NEE runs at the primary and at DiffuseBounceCount more surfaces,
// the hit after the last counted scatter takes emission only, PathTracerHandleHit.hlsli:396-414) is
// DiffuseBounceCount = b + 1 (its default 2 = our Bounces 1, SampleUI.h:226).
// MUTANT_BRIDGE_DEPTH_M1 (K-U9-0's control, tests only): the mapping one short (k1h then reads E a (1 - a^3) / (1 - a)
// = 0.875 at a = 0.5 instead of N = 4's 0.9375).
#if defined(MUTANT_BRIDGE_DEPTH_M1)
#define PT_MAX_BOUNCE_DEPTH (PATH_BOUNCES + 2u)
#else
#define PT_MAX_BOUNCE_DEPTH (PATH_BOUNCES + 3u)
#endif
// The bridge's last surface (the unit rule above): its NEE is the path's last light vertex.
#define PT_LAST_SURFACE (PT_MAX_BOUNCE_DEPTH - 1u)
// No NvReorderThread in the shift: compute kernels (PT\HybridShift.hlsli:357-360).
#define RTXDI_PATHTRACER_USE_REORDERING 0

// A vertex of a path: the primary surface (a render pixel's, RAB_GetGBufferSurface) or a surface a path met.
struct RAB_Surface {
  float3 position;        // on the surface (metres)
  float3 origin;          // where its rays leave on the side the path came from
  float3 normal;          // facing that side
  float3 view_direction;  // toward the camera or the vertex before
  // The base colour it sends light back with: 1 at the primary surface (the GI stream is the light arriving there, as
  // PathTraceTexel's bounce), HitAlbedo's at a path's surface.
  float3 albedo;
  float transmittance;  // leaves, cloth and sails pass this share through (0 at the primary surface)
  float offset;         // SurfaceOffset at it (its sun and torch rays start that far off it)
  float view_depth;     // the primary surface's view Z (RTXDI's linear depth); 0 at a path's surface
};

// dev: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:257 RAB_AreMaterialsSimilar: no material ids in the helper's
// scene (rt_path.hlsli REUSE_RTXDI's bridge, R-1849 arm 1's tag): every pair alike, the normal and depth tests decide
// (bias row: K-U9n / Q-U3d on Matched and the default; [OURS] 23).
struct RAB_Material {
  uint unused;
};

// A light's point and what it gives the surface it was sampled for. ours: `radiance` holds the light arriving with its
// angle (and its falloff: LightArriving; the sun: SunLit's share), as PathRadiance's UnseenLight takes it, so the
// surface's response is its base colour times it (RAB_GetReflectedBsdfRadianceForSurface).
struct RAB_LightSample {
  float3 position;
  float3 radiance;
  uint light;  // PT_SUN_LIGHT, a point light, or RTXDI_InvalidLightIndex
};

// A path segment's trace: its hit's distance (0: none), the hit's normal facing back along the ray and its record's
// flags (rt_scene.hlsli records[].z >> 16).
struct RAB_RayPayload {
  float hit_distance;
  float3 normal;
  uint record_flags;
};

// What RAB_PathTrace is called for (RTXDI_PTPathTraceInvocationType_*): the radiance cache learns from initial paths
// only. No primary surface replacement ([OURS] 28: the helper has no PSR; DLSS-RR reads the twin's inputs).
struct RAB_PathTracerUserData {
  uint path_type;
};

void RAB_PathTracerUserDataSetPathType(inout RAB_PathTracerUserData user_data, uint path_type) {
  user_data.path_type = path_type;
}

RAB_Surface RAB_EmptySurface() { return (RAB_Surface)0; }
bool RAB_IsSurfaceValid(RAB_Surface surface) { return surface.view_depth > 0.f; }
float3 RAB_GetSurfaceWorldPos(RAB_Surface surface) { return surface.position; }
void RAB_SetSurfaceWorldPos(inout RAB_Surface surface, float3 position) { surface.position = position; }
float3 RAB_GetSurfaceNormal(RAB_Surface surface) { return surface.normal; }
void RAB_SetSurfaceNormal(inout RAB_Surface surface, float3 normal) { surface.normal = normal; }
float3 RAB_GetSurfaceViewDir(RAB_Surface surface) { return surface.view_direction; }
float RAB_GetSurfaceLinearDepth(RAB_Surface surface) { return surface.view_depth; }
// The paths' surfaces are diffuse (cosine lobes): roughness 1.
float RAB_GetSurfaceRoughness(RAB_Surface surface) { return 1.f; }
RAB_Material RAB_GetMaterial(RAB_Surface surface) { return (RAB_Material)0; }
bool RAB_AreMaterialsSimilar(RAB_Material a, RAB_Material b) { return true; }
float RAB_RayPayloadGetCommittedHitT(RAB_RayPayload payload) { return payload.hit_distance; }

// The surface's lobe: cosine-weighted around its normal, or (a leaf's, cloth's or sail's transmittance share) around
// the back of it (PathRadiance's pass-through), its base colour / pi in each.
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md RAB_SurfaceEvaluateBrdfPdf (the solid-angle pdf of `direction`).
float RAB_SurfaceEvaluateBrdfPdf(RAB_Surface surface, float3 direction) {
  const float cosine = dot(surface.normal, direction);
  return ((cosine >= 0.f) ? (1.f - surface.transmittance) * cosine : -surface.transmittance * cosine) * (1.f / 3.14159265f);
}
// PathRadiance's draw: the pass-through coin (only where the surface passes light), then the cosine direction.
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md RAB_SurfaceImportanceSampleBrdf.
bool RAB_SurfaceImportanceSampleBrdf(RAB_Surface surface, inout RTXDI_RandomSamplerState rng, out float3 direction) {
  const bool through = surface.transmittance > 0.f && RTXDI_GetNextRandom(rng) < surface.transmittance;
  const float u = RTXDI_GetNextRandom(rng);
  direction = CosineDirection(through ? -surface.normal : surface.normal, u, RTXDI_GetNextRandom(rng));
  return true;
}

RAB_LightSample RAB_EmptyLightSample() {
  RAB_LightSample light_sample = (RAB_LightSample)0;
  light_sample.light = RTXDI_InvalidLightIndex;
  return light_sample;
}
float3 RAB_LightSamplePosition(RAB_LightSample light_sample) { return light_sample.position; }
float3 RAB_LightSampleRadiance(RAB_LightSample light_sample) { return light_sample.radiance; }
// [NV: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/PolymorphicLight.hlsli:251-256] RAB_LightSampleSolidAnglePdf:
// 1 for the point lights, their radiance the limit radiance / pdf (flux / d^2 there, LightArriving here); the sun, a
// direction with no disk in the helper, takes the same limit (FullSample's disk sun has 1 / solidAngle, :614). A shift
// onto the same light keeps Jacobian 1 (HybridShift.hlsli:312) and the target is the light's response (:286).
float RAB_LightSampleSolidAnglePdf(RAB_LightSample light_sample) { return 1.f; }

// The point a surface's sun and torch rays start from (UnseenLight's `surface`) and the one behind it (its `behind`).
float3 PtFront(RAB_Surface surface) { return surface.position + surface.normal * surface.offset; }
float3 PtBehind(RAB_Surface surface) { return surface.position - surface.normal * surface.offset; }

// The sun (PT_SUN_LIGHT) or point light `light` as seen from `surface`: what it gives it, as PathRadiance's UnseenLight
// (SunLit's share with the surface's pass-through, LightArriving), 0 without it (no sun light known, out of reach).
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:160 RAB_SamplePolymorphicLight (`uv` unused: no area).
RAB_LightSample RAB_SamplePolymorphicLight(RAB_LightInfo light, RAB_Surface surface, float2 uv) {
  RAB_LightSample light_sample = RAB_EmptyLightSample();
  if (light.index == PT_SUN_LIGHT) {
    const float4 toward_sun = sun[uint2(0, 0)];
    const float n_dot_l = dot(surface.normal, toward_sun.xyz);
    const float sun_share = (n_dot_l > 0.f) ? n_dot_l : (-n_dot_l * surface.transmittance);
    light_sample.position = surface.position + toward_sun.xyz * RAB_DISTANT_LIGHT_DISTANCE;
    light_sample.light = PT_SUN_LIGHT;
    if (toward_sun.w != 0.f && sun_share > 0.f && light_kept[1].w > 0.f) light_sample.radiance = light_kept[1].rgb * sun_share;
    return light_sample;
  }
  // guard inert: a light_count past b4's 128 lights (rt_rtxdi_bridge.hlsli RAB_SamplePolymorphicLight's).
  if (light.index >= min(light_count, PT_POINT_LIGHTS)) return light_sample;
  float3 direction;
  float light_distance;
  light_sample.radiance = LightArriving(light.index, PtFront(surface), surface.normal, direction, light_distance);
  light_sample.position = lights[light.index].xyz;
  light_sample.light = light.index;
  return light_sample;
}

// The surface's response to a light sample: its base colour times the light arriving (RAB_LightSample's radiance).
float3 RAB_GetReflectedBsdfRadianceForSurface(float3 light_position, float3 light_radiance, RAB_Surface surface) {
  return surface.albedo * light_radiance;
}

// A light sample's shadow ray, as UnseenLight's: the sun's from the surface's front (or from behind it through a leaf,
// cloth or sail), a point light's stopping LIGHT_CLEARANCE short of its lamp.
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:166 RAB_GetConservativeVisibility.
bool RAB_GetConservativeVisibility(RAB_Surface surface, RAB_LightSample light_sample) {
#if defined(MUTANT_BRIDGE_VIS_1)
  return true;
#endif
  if (light_sample.light == PT_SUN_LIGHT) {
    const float3 toward_sun = sun[uint2(0, 0)].xyz;
    return !OCCLUDED_KIND_A((dot(surface.normal, toward_sun) > 0.f) ? PtFront(surface) : PtBehind(surface), toward_sun, 1.0e4f, NO_GRASS_SMOKE);
  }
  const float3 front = PtFront(surface);
  const float light_distance = distance(light_sample.position, front);
  return !OCCLUDED_KIND_A(front, (light_sample.position - front) / max(light_distance, 1e-6f),
                          light_distance - min(LIGHT_CLEARANCE, 0.5f * light_distance), NO_GRASS_SMOKE);
}

// The reach of a ray leaving `surface`: the primary surface's first rays end at FirstRange (Path-Traced Ambient's sky
// past it), a path surface's at bounce_range (PathRadiance's).
float PtRange(RAB_Surface surface) {
  return RAB_IsSurfaceValid(surface) ? FirstRange() : bounce_range;
}

// A reconnection segment's visibility: from the surface's ray origin (the back one toward a point behind a leaf) to
// the vertex at `position`, stopping short of it by its own offset; a sky vertex (RAB_DISTANT_LIGHT_DISTANCE) is open
// when nothing lies within the surface's ray reach (PtRange), from the primary surface also no grass within
// GRASS_AMBIENT_RANGE (PathRadiance's first-ray sky test).
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:166 RAB_GetConservativeVisibility (the position form,
// PT\SpatialResampling.hlsli:159, PT\TemporalResampling.hlsli:244).
bool RAB_GetConservativeVisibility(RAB_Surface surface, float3 position) {
#if defined(MUTANT_BRIDGE_VIS_1)
  return true;
#endif
  const float3 start = (dot(position - surface.position, surface.normal) >= 0.f) ? surface.origin : PtBehind(surface);
  const float vertex_distance = distance(position, start);
  const float3 direction = (position - start) / max(vertex_distance, 1e-6f);
  if (vertex_distance >= 0.5f * RAB_DISTANT_LIGHT_DISTANCE) {
    const float range = PtRange(surface);
    if (RAB_IsSurfaceValid(surface) && Occluded(start, direction, min(range, GRASS_AMBIENT_RANGE), GRASS_STILL)) return false;
    return !SURFACE_OCCLUDED(start, direction, range);
  }
  return !SURFACE_OCCLUDED(start, direction, vertex_distance - min(2.f * SurfaceOffset(distance(position, Camera())), 0.5f * vertex_distance));
}

// The light a reconnected vertex at `position` sends (`radiance`) as `surface` takes it: its lobe's base colour / pi x
// the cosine (RAB_SurfaceEvaluateBrdfPdf's share), at the primary surface ContactShade by the vertex's distance from
// the surface's ray start (PathTraceTexel's and ProbeTexel's ContactShade(first_distance), the traced RayT from
// TexelSurface's origin: rt_path.hlsli:1168, :2464; ReuseTarget's from each start, :1377-1386). C4 (step-2 ruling
// check N1): RAB_PathTrace's ContactShade takes the same expression on the same stored values (the hit and
// `from.origin`), so the identity shift stays exact.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_LightSampling.hlsli:96
// RAB_GetPTSampleTargetPdfForSurface (the reflected radiance, BSDF x cosine).
float3 RAB_GetPTSampleTargetPdfForSurface(float3 position, float3 radiance, RAB_Surface surface) {
  const float3 to_vertex = position - surface.position;
  const float vertex_distance = length(to_vertex);
  const float lobe = RAB_SurfaceEvaluateBrdfPdf(surface, to_vertex / max(vertex_distance, 1e-6f));
  const float contact = RAB_IsSurfaceValid(surface) ? ContactShade(distance(position, surface.origin)) : 1.f;
  // precise: the initial path's and the shift's targets must contract alike (K-U9-0's identity, relative 1e-5).
  precise const float3 target = max(surface.albedo * radiance * (lobe * contact), 0.f);
  return target;
}

// Analytic lights only: NEE's weight is 1 (no BRDF ray meets a light).
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/RAB_MISCallbacks.hlsli:33-35.
float RAB_GetMISWeightForNEE(uint light, RAB_LightSample light_sample, float3 light_direction, float light_pdf, float scatter_pdf) {
  return 1.f;
}

// No denoiser guides from the shift ([OURS] 28: no primary surface replacement).
void RAB_LastBounceDenoiserCallback(float3 light_position, RAB_Surface surface, inout RAB_PathTracerUserData user_data) {}

// This trace's light index as the last trace's (b4's light_previous) or back; -1: none. The sun is the sun.
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:139 RAB_TranslateLightIndex.
// dev: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:139: back (previous to current) by a search of this trace's
// list, not PT DI's group map (rt_di_surface.hlsli DiCurrentBuild: a barrier the module's passes do not have); called
// once per temporal shift onto a point light (HybridShift.hlsli:243); the first match, as PT DI's InterlockedMin.
int RAB_TranslateLightIndex(uint index, bool current_to_previous) {
  if (index == PT_SUN_LIGHT) return (int)PT_SUN_LIGHT;
  if (index >= PT_POINT_LIGHTS) return -1;
  if (current_to_previous) {
    LIGHT_PREVIOUS_WORDS(index, words, lane)
    const uint previous = LIGHT_PREVIOUS_BYTE(index, words, lane);
    return (previous != NO_LIGHT) ? (int)previous : -1;
  }
  [loop]
  for (uint light = 0u; light < min(light_count, PT_POINT_LIGHTS); ++light) {
    LIGHT_PREVIOUS_WORDS(light, words, lane)
    if (LIGHT_PREVIOUS_BYTE(light, words, lane) == index) return (int)light;
  }
  return -1;
}

// The primary surface at render pixel `pixel` (under Ray Reconstruction the bounce is a texel a render pixel:
// TexelSurface's texel is the pixel), else an empty one (off the bounce texels, the sky). Its rays start where
// PathTraceTexel's do (TexelSurface's origin).
// dev: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:73 RAB_GetGBufferSurface(previous): the last frame's G-buffer
// is U9n's (its temporal pass's input, b_u3d_1215 5.3 census); U9-0's callers (initial sampling, the shift onto the
// pixel's own surface) read this frame's only: `previous` returns an empty surface here.
RAB_Surface RAB_GetGBufferSurface(int2 pixel, bool previous) {
  RAB_Surface surface = RAB_EmptySurface();
  if (previous || any(pixel < 0) || pixel.x >= (int)bounce_width || pixel.y >= (int)bounce_height) return surface;
  float3 normal;
  float3 origin;
  const float4 position = TexelSurface(uint2(pixel), normal, origin);
  if (position.w <= 0.f) return surface;
  surface.position = position.xyz;
  surface.origin = origin;
  surface.normal = normal;
  surface.view_direction = normalize(Camera() - position.xyz);
  surface.albedo = 1.f;
  surface.offset = SurfaceOffset(position.w);
  // src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:103 RAB_GetSurfaceLinearDepth (the view Z; motion .z its
  // change), as PT DI's bridge.
  surface.view_depth = ClipOf(position.xyz, view_projection).w;
  return surface;
}

// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:109 RAB_ClampSamplePositionIntoView (the bounce texels).
int2 RAB_ClampSamplePositionIntoView(int2 pixel, bool previous) {
  return clamp(pixel, 0, int2(bounce_width, bounce_height) - 1);
}

// Compatibility-guided neighbour selection's G-buffer read (Matched ReSTIR Neighbours, Q10 (c)): false off the screen
// or on the sky.
// src: spec:rtxdi@fdbd9b3:Doc/ShaderAPI-RestirPT.md:89 RAB_GetNeighborSelectionSurface.
bool RAB_GetNeighborSelectionSurface(int2 pixel, out float3 world_normal, out float3 world_position, out float view_depth) {
  world_normal = 0.f;
  world_position = 0.f;
  view_depth = 0.f;
  if (any(pixel < 0) || pixel.x >= (int)bounce_width || pixel.y >= (int)bounce_height) return false;
  float3 origin;
  const float4 position = TexelSurface(uint2(pixel), world_normal, origin);  // RAB_GetGBufferSurface's texel
  if (position.w <= 0.f) {
    world_normal = 0.f;
    return false;
  }
  world_position = position.xyz;
  view_depth = ClipOf(position.xyz, view_projection).w;
  return true;
}

#if defined(RTXDI_PT_DUPLICATION_MAP)
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_Buffers.hlsli:142-148
// RAB_GetDuplicationMapCount: 0 outside the viewport, else round(saturate(map.x) x 255).
uint RAB_GetDuplicationMapCount(int2 previous_pixel) {
#if defined(MUTANT_DUP_COUNT_0)
  return 0u;
#endif
  if (any(previous_pixel < 0) || any(previous_pixel >= int2(bounce_width, bounce_height))) return 0u;
  return uint(round(saturate(RTXDI_PT_DUPLICATION_MAP[uint2(previous_pixel)].x) * 255.f));
}
#endif

#include "Rtxdi/PT/ReSTIRPTParameters.h"
// The module's reservoirs (RTXDI_PackedPTReservoir, 64 B; PT\Reservoir.hlsli:28-30): U9n's passes bind them (3 slices at
// the library's pitch, b_u3d_1215 3.2); U9-0's lab kernel stores none.
RWStructuredBuffer<RTXDI_PackedPTReservoir> pt_reservoirs : register(u90);
#define RTXDI_PT_RESERVOIR_BUFFER pt_reservoirs
#include "Rtxdi/PT/Reservoir.hlsli"

// No denoiser guides from the shift ([OURS] 28).
void RAB_ReconnectionDenoiserCallback(RTXDI_PTReservoir neighbor_sample, RAB_Surface surface, inout RAB_PathTracerUserData user_data) {}

#include "Rtxdi/Utils/BrdfRaySample.hlsli"
#include "Rtxdi/Utils/SampledLightData.hlsli"
#include "Rtxdi/PT/PathTracerContext.hlsli"
#include "Rtxdi/PT/PathTracerRandomContext.hlsli"

// An NEE candidate's light reference (no uv: no area), as the reservoir stores it.
RTXDI_SampledLightData PtLightData(uint light) {
  RTXDI_SampledLightData light_data = RTXDI_SampledLightData_CreateInvalidData();
  RTXDI_SampledLightData_SetLightData(light_data, light);
  return light_data;
}

// The path from the context's surface (the primary one, or the replay's start) by PathRadiance's rules, through RTXDI's
// path tracer context: every light a path finds is one RIS candidate (RecordEmissiveLightSample: the screen's,
// previous frame's, radiance cache's or SHaRC's light where the path ends, the last surface's open shade;
// RecordNeeLightSample: the sun and the torch light at a surface nobody saw; RecordEnvironmentMapLightSample: the sky).
// Path decisions take the replay sampler (its directions, pass-throughs and CACHE_RELEARN coins: a random replay walks
// the same path), the lights' picks the initial one (RTXDI's split, RestirPT.md:43-60). During a replay the context
// takes no light but the replayed path's (ShouldSampleNee false; emissive only at its last vertex) and the shift does
// the last bounce to an NEE light itself (HybridShift.hlsli:289-336).
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/RAB_PathTracer.hlsli:499-559.
template <typename PTContextType>
void RAB_PathTrace(inout RTXDI_PathTracerContext<PTContextType> ctx, inout RTXDI_PathTracerRandomContext random,
                   inout RAB_PathTracerUserData user_data) {
  const bool initial = user_data.path_type == RTXDI_PTPathTraceInvocationType_Initial;
#if defined(MUTANT_REPLAY_SEED)
  // K-U9-0's control (b_u3d_1215 5.4): a replay one draw off its seed walks another path (must break the "> 2" class).
  if (!initial) RTXDI_GetNextRandom(random.replayRandomSamplerState);
#endif
  const float4 shade = float4(KeptShade(), light_kept[1].w);  // w: the sun's light known
  // The radiance cache's add (PathRadiance's): an initial path's first surface nobody saw and the light found past it.
  float3 radiance = 0.f;
  bool unseen = false;
  float3 unseen_position = 0.f;
  float3 unseen_normal = 0.f;
  float3 unseen_throughput = 1.f;
  float3 radiance_before = 0.f;
  [loop]
  while (ctx.GetBounceDepth() <= ctx.GetMaxPathBounce()) {
    ctx.BeginPathState();
    const RAB_Surface from = ctx.GetIntersectionSurface();
    RTXDI_BrdfRaySample ray_sample = RTXDI_EmptyBrdfRaySample();
    RAB_SurfaceImportanceSampleBrdf(from, random.replayRandomSamplerState, ray_sample.outDirection);
    ray_sample.outPdf = RAB_SurfaceEvaluateBrdfPdf(from, ray_sample.outDirection);
    ray_sample.brdfTimesNoL = from.albedo * ray_sample.outPdf;
    ray_sample.properties.SetContinuous();
    ray_sample.properties.SetDiffuse();
    ctx.SetBrdfRaySample(ray_sample);
    if (!ctx.ValidContinuationRayBrdfOverPdf()) break;
    ctx.MultiplyPathThroughput(ctx.GetContinuationRayBrdfOverPdf());
    const bool through = dot(ray_sample.outDirection, from.normal) < 0.f;
    RayDesc ray;
    ray.Origin = through ? PtBehind(from) : from.origin;
    ray.Direction = ray_sample.outDirection;
    ray.TMin = 0.f;
    ray.TMax = PtRange(from);
    TRACE_SURFACE(query, ray)
    const bool hit = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    // [OURS] 30 (U9-0): the context records a segment between surface points (RAB_GetSurfaceWorldPos): from `from`'s
    // position to the hit, its direction's lobe density for the pdf (a cosine lobe's base colour / pdf is the same in
    // every direction, so the throughput keeps its factor). Reason: PathRadiance's rays start off the surface
    // (SurfaceOffset, LeavingOrigin: R-593's escapes; the official 4-ulp start leaks there again, R-810's read),
    // FullSample's at ulp offsets (RAB_PathTracer.hlsli:146-159): with the traced ray's own start and direction the
    // shift's Jacobian and reconnection (from surface points, HybridShift.hlsli:80-111) would differ from the initial
    // path's by about offset / distance, so the identity shift (K-U9-0) would not return the stored target. Traced
    // first: the context's reconnection analysis reads the recorded segment (it reads no trace result,
    // InitialSamplingPathTracerContext.hlsli:60-122). Cost: the recorded pdf is the segment direction's, about
    // offset / distance from the drawn one's; it enters the shifts only (the throughput keeps its factor; emission and
    // NEE take MIS weight 1, InitialSamplingPathTracerContext.hlsli:176, RAB_GetMISWeightForNEE above). ContactShade is
    // measured from the ray's start, as the twin's (C4, below), not along this segment. The break below fires only at a
    // degenerate segment (step-2 ruling check N2). Bias rows: Q-U3d's `junction` mask (b_u3d_1215 5.6) and U9n's Q;
    // K-U9-0's equivalence cells guard [OURS] 31's copy, not this rule.
    float3 hit_position = 0.f;
    RAB_RayPayload payload = (RAB_RayPayload)0;
    RayDesc segment = ray;
    segment.Origin = from.position;
    if (hit) {
      const uint record_index = query.CommittedInstanceID() + query.CommittedGeometryIndex();
      hit_position = ray.Origin + ray.Direction * query.CommittedRayT();
      payload.hit_distance = distance(hit_position, from.position);
      payload.normal = HitNormal(record_index, query.CommittedPrimitiveIndex(), ray.Direction, query.CommittedObjectToWorld3x4());
      payload.record_flags = records[record_index].z >> 16;
      segment.Direction = (hit_position - from.position) / max(payload.hit_distance, 1e-6f);
      ray_sample.outDirection = segment.Direction;
      ray_sample.outPdf = RAB_SurfaceEvaluateBrdfPdf(from, segment.Direction);
      ray_sample.brdfTimesNoL = from.albedo * ray_sample.outPdf;
      ctx.SetBrdfRaySample(ray_sample);
      // A hit behind `from`'s plane (segment pdf 0): no segment to record. A start off the surface along its normal
      // (a planar pixel's, LeavingOrigin's off a path surface: rt_scene.hlsli:819-821, :852-854) lies in front of that
      // plane and the cosine draw keeps n.dir >= 0, so this fires only where the start was moved toward the camera
      // (RayOrigin's non-planar start, StartPast: rt_camera.hlsli:122-136) at a primary pixel whose (guide) normal
      // faces away from the camera. Rare edge pixels, not junctions.
      if (!(payload.hit_distance > 0.f) || !ctx.ValidContinuationRayBrdfOverPdf()) break;
    }
    ctx.SetContinuationRay(segment);
    if (!ctx.AnalyzePathReconnectibilityBeforeTrace()) break;
    ctx.SetTraceResult(payload);
    if (!hit) {
      ctx.RecordPathRadianceMiss(random.initialRandomSamplerState);
#if defined(PATH_PROBE)
      if (ProbeFurnace()) {
        probe_left = probe_grazed ? 2u : 1u;  // the furnace's box left: ProbeTexel drops the ray (PathRadiance's)
        break;
      }
#endif
      // PathRadiance's sky: past the first surface the game's ambient by direction, calibrated at the surface the ray
      // left; from the primary surface only with Path-Traced Ambient and no grass within GRASS_AMBIENT_RANGE.
      float3 sky = 0.f;
      if (!RAB_IsSurfaceValid(from)) {
        sky = SkyLight(ray.Direction, shade.rgb) * SkyCalibration(through ? -from.normal : from.normal);
      } else if ((path_flags & PATH_AMBIENT) != 0u && !Occluded(ray.Origin, ray.Direction, min(ray.TMax, GRASS_AMBIENT_RANGE), GRASS_STILL)) {
        sky = SkyLight(ray.Direction, shade.rgb) * SkyCalibration(from.normal);
      }
      // dev: the sky sample's light is the base pixel's calibration (SkyCalibration of its normal) when a shift
      // reconnects to it (stored in the reservoir, HybridShift.hlsli:131-143): smooth in the normal. Bias row: Q-U3d on
      // a Path-Traced Ambient scene; if Q shows it, U9n applies SkyCalibration at the receiver instead
      // (RAB_GetPTSampleTargetPdfForSurface).
      if (any(sky > 0.f)) {
        ctx.RecordEnvironmentMapLightSample(sky, from, random.initialRandomSamplerState);
        radiance += ctx.GetPathThroughput() * sky;
      }
      break;
    }
    // ContactShade on the first segment's light, by the hit's distance from the ray's start (PathTraceTexel's
    // ContactShade(first_distance), the RayT from TexelSurface's origin: rt_path.hlsli:1168, :2464; at the primary
    // surface `ray.Origin` is `from.origin`, no pass-through there), before the context records the vertex: the
    // replay's prefix throughput (HybridShiftPathTracerContext.hlsli:174) holds it too. C4 (step-2 ruling check N1):
    // not the recorded segment's length from the surface point ([OURS] 30's), which made contacts brighter than the
    // twin's (+13 % at 20 m, +35 % at 50 m view depth); distance(), not CommittedRayT():
    // RAB_GetPTSampleTargetPdfForSurface recomputes this expression from the stored hit and origin, and CommittedRayT()
    // differs from it by about ulp(world position) / RayT. Not in the furnace (ProbeTexel's 1 there: K1's closed form
    // has no contact factor).
#if defined(PATH_PROBE)
    if (RAB_IsSurfaceValid(from) && !ProbeFurnace()) {
      ctx.MultiplyPathThroughput(ContactShade(distance(hit_position, from.origin)));
    }
#else
    if (RAB_IsSurfaceValid(from)) ctx.MultiplyPathThroughput(ContactShade(distance(hit_position, from.origin)));
#endif
    RAB_Surface surface = RAB_EmptySurface();
    surface.position = hit_position;
    surface.normal = payload.normal;
    surface.view_direction = -segment.Direction;
    surface.offset = SurfaceOffset(distance(surface.position, Camera()));
    surface.origin = LeavingOrigin(PtFront(surface), ray.Direction, surface.offset, query.CommittedRayT());
#if defined(PATH_PROBE)
    if (ProbeFurnace()) {
      // K-U9-0's furnace (rt_pt_bridge_lab.cs_6_5.hlsl sets probe_running): rt_path.hlsli PROBE_FURNACE's, every
      // surface albedo a emitting a x E (E = 1); no screen, cache, sky, sun, local lights or pass-through.
      const uint albedo_code = (probe_mode >> 16) & 0xFFu;
      surface.albedo = ((albedo_code == 0u) ? 100.f : (float)albedo_code) / 200.f;
      ctx.RecordPathIntersection(surface);
      if (ctx.IsPathTerminated()) break;
      if (ctx.ShouldSampleEmissiveSurfaces()) ctx.RecordEmissiveLightSample(surface.albedo, from, random.initialRandomSamplerState);
      // The last furnace surface one below the module's maxBounceDepth (the initial context's: the unit rule's
      // mapping, which MUTANT_BRIDGE_DEPTH_M1 shortens): N = PATH_BOUNCES + 1 surfaces, PathRadiance's.
      if (ctx.GetBounceDepth() + 1u >= ctx.GetMaxPathBounce()) break;
      if (abs(dot(ray.Direction, payload.normal)) < PROBE_GRAZING) probe_grazed = true;
      ctx.IncreaseBounceDepth();
      continue;
    }
#endif
    surface.transmittance = ((payload.record_flags & (RECORD_MASKED | RECORD_GRASS)) == RECORD_MASKED) ? LEAF_TRANSMITTANCE
                            : (((payload.record_flags & RECORD_THIN) != 0u) ? THIN_TRANSMITTANCE : 0.f);
    // CACHE_RELEARN's coin (PathRadiance's), on the replay sampler: a replay takes the same.
    // dev: whether the screen's or cache's light ends the path hangs on the incoming segment's length (CacheCellSize,
    // SHaRC's voxel) and that coin; a reconnection at rcVertexLength 2 reuses the stored light and never re-asks the
    // gate (R-938's CacheReach adds distance to it). Bias row: Q-U3d near walls (short segments).
    const bool relearn = RTXDI_GetNextRandom(random.replayRandomSamplerState) < CACHE_RELEARN;
    float3 light_there;
    // PathRadiance's gate (rt_path.hlsli:1192) with its probe macros (both true in a player's helper, :1037-1038):
    // PROBE_SCREEN at the vertex (RTXDI depth 2 = PathRadiance's vertex 0, PathTracerState.hlsli:158), PROBE_CACHE
    // (none at PROBE_ESTIMATOR_NO_CACHE). K-U9-0's equivalence cell at PROBE_REFERENCE (no screen, no cache,
    // :1027-1031) needs both (step-2 ruling F1 / C1, its check N3).
    const bool cache_asked = PROBE_CACHE() && !relearn && query.CommittedRayT() >= CacheCellSize(surface.position);
    bool screen = PROBE_SCREEN(ctx.GetBounceDepth() - 2u)
                  && HitLight(surface.position, surface.normal, light_there, cache_asked);
#if defined(SHARC)
    if (!screen) {
      const SharcHitData sharc_hit = {surface.position, surface.normal};
      screen = query.CommittedRayT() > SharcVoxelSize(surface.position) * 1.7320508f && SharcGetCachedRadiance(Sharc(), sharc_hit, light_there, false);
    }
#endif
    if (!screen) surface.albedo = HitAlbedo(surface.position, surface.normal);
    ctx.RecordPathIntersection(surface);
    if (ctx.IsPathTerminated()) break;
    if (screen) {
      // The light the screen (or the caches) knows leaving it: the path ends there.
      if (ctx.ShouldSampleEmissiveSurfaces()) ctx.RecordEmissiveLightSample(light_there, from, random.initialRandomSamplerState);
      radiance += ctx.GetPathThroughput() * light_there;
      break;
    }
    if (!unseen) {
      unseen = true;
      unseen_position = surface.position;
      unseen_normal = surface.normal;
      unseen_throughput = ctx.GetPathThroughput();
      radiance_before = radiance;
    }
    if (ctx.ShouldSampleNee()) {
      // UnseenLight's sun (SunLit) and torch light, each its own candidate with its own light index.
      RAB_LightSample sun_sample = RAB_SamplePolymorphicLight((RAB_LightInfo)PT_SUN_LIGHT, surface, 0.f);
      if (any(sun_sample.radiance > 0.f) && RAB_GetConservativeVisibility(surface, sun_sample)) {
        const float3 sun_light = RAB_GetReflectedBsdfRadianceForSurface(sun_sample.position, sun_sample.radiance, surface);
        const float3 toward_sun = sun[uint2(0, 0)].xyz;
        ctx.RecordNeeLightSample(PtLightData(PT_SUN_LIGHT), sun_light, 1.f, RAB_SurfaceEvaluateBrdfPdf(surface, toward_sun),
                                 sun_sample, random.initialRandomSamplerState);
        radiance += ctx.GetPathThroughput() * sun_light;
      }
      if ((path_flags & PATH_LOCAL_LIGHTS) != 0u && !(SeenLightRelit() && !TORCH_LIGHT_IN_PATHS)) {
        // TorchLight's pick in NEE's form (a light index and its odds): TORCH_REGIR's cell candidates resampled by what
        // each gives (RTXDI's streaming RIS), else LocalLights' two picks among the first 32 (each its own candidate,
        // half its light).
        if (TORCH_REGIR) {
          const RabRegirSurface at = {PtFront(surface), surface.normal};
          const RTXDI_LocalLightSelectionContext cell = RTXDI_InitializeLocalLightSelectionContextReGIRRIS(
              random.initialCoherentRandomSamplerState, RegirLights(), (RTXDI_RISBufferSegmentParameters)0, regir, at);
          RTXDI_DIReservoir kept = RTXDI_EmptyDIReservoir();
          RAB_LightSample kept_sample = RAB_EmptyLightSample();
          [loop]
          for (uint candidate = 0u; candidate < TORCH_CANDIDATES; ++candidate) {
            RAB_LightInfo light;
            uint index;
            float weight;
            RTXDI_SelectNextLocalLight(cell, RTXDI_GetNextRandom(random.initialRandomSamplerState), light, index, weight);
            RAB_LightSample light_sample = RAB_EmptyLightSample();
            if (weight > 0.f) light_sample = RAB_SamplePolymorphicLight(light, surface, 0.f);
            if (RTXDI_StreamSample(kept, index, 0.f, RTXDI_GetNextRandom(random.initialRandomSamplerState), Luminance(light_sample.radiance),
                                   weight / (float)TORCH_CANDIDATES)) {
              kept_sample = light_sample;
            }
          }
          RTXDI_FinalizeResampling(kept, 1.f, 1.f);
          if (kept.weightSum > 0.f && RAB_GetConservativeVisibility(surface, kept_sample)) {
            const float3 torch_light = RAB_GetReflectedBsdfRadianceForSurface(kept_sample.position, kept_sample.radiance, surface) * kept.weightSum;
            ctx.RecordNeeLightSample(PtLightData(kept_sample.light), torch_light, 1.f / kept.weightSum,
                                     RAB_SurfaceEvaluateBrdfPdf(surface, normalize(kept_sample.position - surface.position)), kept_sample,
                                     random.initialRandomSamplerState);
            radiance += ctx.GetPathThroughput() * torch_light;
          }
        } else {
          [loop]
          for (uint pick = 0u; pick < 2u; ++pick) {
            // LocalLight's reservoir pick by what each light gives, one number.
            float u = RTXDI_GetNextRandom(random.initialRandomSamplerState);
            float total = 0.f;
            float picked_weight = 0.f;
            RAB_LightSample picked = RAB_EmptyLightSample();
            [loop]
            for (uint index = 0u; index < min(light_count, 32u); ++index) {
              const RAB_LightSample light_sample = RAB_SamplePolymorphicLight((RAB_LightInfo)index, surface, 0.f);
              const float weight = Luminance(light_sample.radiance);
              if (weight <= 0.f) continue;
              total += weight;
              const float odds = weight / total;
              if (u < odds) {
                picked = light_sample;
                picked_weight = weight;
                u /= odds;
              } else {
                u = saturate((u - odds) / max(1.f - odds, 1e-6f));
              }
            }
            if (picked_weight <= 0.f || !RAB_GetConservativeVisibility(surface, picked)) continue;
            const float3 torch_light = RAB_GetReflectedBsdfRadianceForSurface(picked.position, picked.radiance, surface) * (0.5f * total / picked_weight);
            ctx.RecordNeeLightSample(PtLightData(picked.light), torch_light, 2.f * picked_weight / total,
                                     RAB_SurfaceEvaluateBrdfPdf(surface, normalize(picked.position - surface.position)), picked,
                                     random.initialRandomSamplerState);
            radiance += ctx.GetPathThroughput() * torch_light;
          }
        }
      }
    }
    if (ctx.GetBounceDepth() >= PT_LAST_SURFACE) {
      // PathRadiance's last vertex: its open shade (base colour x KeptShade) as the light leaving it, no ray past it.
      const float3 tail = surface.albedo * shade.rgb;
      if (ctx.ShouldSampleEmissiveSurfaces()) ctx.RecordEmissiveLightSample(tail, from, random.initialRandomSamplerState);
      radiance += ctx.GetPathThroughput() * tail;
      break;
    }
    ctx.IncreaseBounceDepth();
  }
  // The first unseen surface's light feeds the radiance cache once the sun's light is known (PathRadiance's), from
  // initial paths only (a replay re-walks a neighbour's path).
  if (initial && PROBE_ADDS() && unseen && shade.w > 0.f && all(unseen_throughput > 1.0000807e-3f)) {
    CacheAdd(unseen_position, unseen_normal, (radiance - radiance_before) / unseen_throughput);
  }
}

#else
#error "ReSTIR PT's bridge: the unified mode's builds only (-D UNIFIED_PT)"
#endif  // UNIFIED_PT

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RTXDI_PT_BRIDGE_HLSLI_
