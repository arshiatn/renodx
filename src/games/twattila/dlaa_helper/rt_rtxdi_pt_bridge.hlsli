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
// [OURS] 22: the path tracer inside RAB_PathTrace is the helper's (rt_path.hlsli PathRadiance's per-vertex rules, called
// as its own functions: TRACE_SURFACE, KnownLight (HitLight's screen / previous-frame / radiance-cache light, SHaRC),
// UnseenLight's sun and torch light (SunLit, SunReaches, UnseenLocalLights, PickTorchLight, PickLocalLight,
// LightReaches), EscapedSky's sky, SurfaceTransmittance's pass-through, ContactShade, AddUnseenLight's radiance cache add,
// R-1815's path end), not FullSample's PathTracer\; the SDK leaves the path tracer to the application
// (spec:rtxdi@fdbd9b3:Doc/ShaderAPI-RestirPT.md:87). FullSample's Medium path-tracer fields and ours (b_u3d_1215 3.1's
// table):
//  - Russian roulette (FullSample on, 0.8) and its minimum throughput (0.05): none, as PathRadiance (a throughput floor
//    cuts paths: biased, and K1's a = 0.5, N = 7 tail sits below 0.05).
//  - mirror bounce budget (4): none needed: the paths' surfaces are all diffuse (no delta lobe).
//  - light sampling MIS: the lights are analytic (sun, b4's point lights: never hit by a ray, NEE weight 1,
//    FullSample RAB_MISCallbacks.hlsli:33-35); the screen's light and the sky have no NEE counterpart (weight 1).
//  - emissive hit and sky miss on the secondary hit (FullSample off: its DI owns them): on, the screen's light and
//    Path-Traced Ambient's sky are the GI stream's own light (PT DI shades only the primary surface's torches).
//  - NEE's local lights (FullSample Medium: Power_RIS, 4 samples, UserInterface.cpp:391-394): TorchLight's pick
//    (TORCH_REGIR's cell, TORCH_CANDIDATES streamed by what each gives; else LocalLights' LOCAL_LIGHT_PICKS picks among
//    the first 32), plus the sun (SunLit), as PathRadiance's UnseenLight.
// [OURS] 31 (the temporary copy of those rules) lapsed at U9-0's factoring (step-2 ruling C2 / R3; review M4): each
// per-vertex rule is the shared function PathRadiance calls. The bridge's own: the loop and its Record* order (R7.9), the
// per-light NEE split (UnseenLight's sum as candidates; TorchLight's choice TORCH_REGIR ? torch pick : LocalLights' picks,
// each with its estimator factor: R-1953 S2 moves that factor into LightPick), the first segment's ContactShade, the
// furnace, the test tail, the relearn coin on the replay sampler and the unseen bookkeeping. A change to a shared function
// lands in both; one at its callers' gates (R-938's screen gate, ContactShade) needs this file too (R-1953 S3).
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
// PathRadiance's R-575 (b) screen route (SCREEN_ROUTE_AND, short_go_on) and PATH_TEST_ROWS' traced tail have no form here
// (R-1953 S4): a build that asks for them would diverge from the twin without notice.
#if defined(SHORT_RANGE_ASKED) || defined(MUTANT_SHORT_NO_DIRECT) || defined(PATH_TEST_ROWS)
#error "ReSTIR PT's bridge has no R-575 (b) screen route or traced tail"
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
// maxBounceDepth), then R-1815's extra segment: its hit (depth b + 3, vertex b + 1) takes only a known light, its miss
// the sky, no ray past it (the path-end controls: the last surface's tail instead). The furnace counts those b + 1
// surfaces: K1's N = b + 1 (k1h: b 3, N 4; k1h7: 6, 7). RTXPT's count for the same paths (PathTracer.hlsli:36-41: a
// path stops once its diffuse bounces pass DiffuseBounceCount; NEE runs at the primary and at DiffuseBounceCount more
// surfaces, the hit after the last counted scatter takes emission only, PathTracerHandleHit.hlsli:396-414) is
// DiffuseBounceCount = b + 1 (its default 2 = our Bounces 1, SampleUI.h:226).
// MUTANT_BRIDGE_DEPTH_M1 (K-U9-0's control, tests only): the mapping one short (k1h then reads E a (1 - a^3) / (1 - a)
// = 0.875 at a = 0.5 instead of N = 4's 0.9375).
#if defined(MUTANT_BRIDGE_DEPTH_M1)
#define PT_MAX_BOUNCE_DEPTH (PATH_BOUNCES + 2u)
#else
#define PT_MAX_BOUNCE_DEPTH (PATH_BOUNCES + 3u)
#endif
// The bridge's last surface (the unit rule above): its NEE is the path's last light vertex; past it only R-1815's segment.
// A constant, not ctx.GetMaxPathBounce() (the furnace's test): a replay context may carry a shorter maximum, the path's end
// is the initial context's. The host's maxBounceDepth (U9n) must be PT_MAX_BOUNCE_DEPTH.
#define PT_LAST_SURFACE (PT_MAX_BOUNCE_DEPTH - 1u)
// No NvReorderThread in the shift: compute kernels (PT\HybridShift.hlsli:357-360).
#define RTXDI_PATHTRACER_USE_REORDERING 0

// A vertex of a path: the primary surface (a render pixel's, RAB_GetGBufferSurface) or a surface a path met.
struct RAB_Surface {
  float3 position;        // on the surface (metres)
  float3 origin;          // where its rays (its sun and torch rays too) leave on the side the path came from
  float3 behind;          // where they leave on the other side (through a leaf, cloth or sail; toward a sun behind it)
  float3 normal;          // facing that side
  float3 view_direction;  // toward the camera or the vertex before
  // The base colour it sends light back with: 1 at the primary surface (the GI stream is the light arriving there, as
  // PathTraceTexel's bounce), HitAlbedo's at a path's surface.
  float3 albedo;
  float transmittance;  // leaves, cloth and sails pass this share through (0 at the primary surface)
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

// The sun (PT_SUN_LIGHT) or point light `light` as seen from `surface`: what it gives it, as PathRadiance's UnseenLight
// (SunLit's light at base colour 1 and no shadow ray: its share with the surface's pass-through; LightArriving), 0 without
// it (no sun light known, out of reach).
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:160 RAB_SamplePolymorphicLight (`uv` unused: no area).
RAB_LightSample RAB_SamplePolymorphicLight(RAB_LightInfo light, RAB_Surface surface, float2 uv) {
  RAB_LightSample light_sample = RAB_EmptyLightSample();
  if (light.index == PT_SUN_LIGHT) {
    light_sample.position = surface.position + sun[uint2(0, 0)].xyz * RAB_DISTANT_LIGHT_DISTANCE;
    light_sample.light = PT_SUN_LIGHT;
    light_sample.radiance = SunLit(surface.origin, surface.behind, surface.normal, 1.f, surface.transmittance, 1.f);
    return light_sample;
  }
  // guard inert: a light_count past b4's 128 lights (rt_rtxdi_bridge.hlsli RAB_SamplePolymorphicLight's).
  if (light.index >= min(light_count, PT_POINT_LIGHTS)) return light_sample;
  float3 direction;
  float light_distance;
  light_sample.radiance = LightArriving(light.index, surface.origin, surface.normal, direction, light_distance);
  light_sample.position = lights[light.index].xyz;
  light_sample.light = light.index;
  return light_sample;
}

// The surface's response to a light sample: its base colour times the light arriving (RAB_LightSample's radiance).
float3 RAB_GetReflectedBsdfRadianceForSurface(float3 light_position, float3 light_radiance, RAB_Surface surface) {
  return surface.albedo * light_radiance;
}

// A light sample's shadow ray, UnseenLight's: the sun's (SunReaches: from the surface's front, or from behind it through
// a leaf, cloth or sail), a point light's (LightReaches: from the front, stopping LIGHT_CLEARANCE short of its lamp).
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:166 RAB_GetConservativeVisibility.
bool RAB_GetConservativeVisibility(RAB_Surface surface, RAB_LightSample light_sample) {
#if defined(MUTANT_BRIDGE_VIS_1)
  return true;
#endif
  if (light_sample.light == PT_SUN_LIGHT) return SunReaches(surface.origin, surface.behind, surface.normal);
  const float light_distance = distance(light_sample.position, surface.origin);
  return LightReaches(surface.origin, (light_sample.position - surface.origin) / max(light_distance, 1e-6f), light_distance);
}

// The reach of a ray leaving `surface`: the primary surface's first rays end at FirstRange (Path-Traced Ambient's sky
// past it), a path surface's at bounce_range (PathRadiance's).
float PtRange(RAB_Surface surface) {
  return RAB_IsSurfaceValid(surface) ? FirstRange() : bounce_range;
}

// A reconnection segment's visibility: from the surface's ray origin (the back one toward a point behind a leaf) to
// the vertex at `position`, stopping short of it by its own offset; a sky vertex (RAB_DISTANT_LIGHT_DISTANCE) is open
// when nothing lies within the surface's ray reach (PtRange), from the primary surface also where FirstSkyOpen
// (EscapedSky's first-ray sky test).
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:166 RAB_GetConservativeVisibility (the position form,
// PT\SpatialResampling.hlsli:159, PT\TemporalResampling.hlsli:244).
bool RAB_GetConservativeVisibility(RAB_Surface surface, float3 position) {
#if defined(MUTANT_BRIDGE_VIS_1)
  return true;
#endif
  const float3 start = (dot(position - surface.position, surface.normal) >= 0.f) ? surface.origin : surface.behind;
  const float vertex_distance = distance(position, start);
  const float3 direction = (position - start) / max(vertex_distance, 1e-6f);
  if (vertex_distance >= 0.5f * RAB_DISTANT_LIGHT_DISTANCE) {
    const float range = PtRange(surface);
    if (RAB_IsSurfaceValid(surface) && !FirstSkyOpen(start, direction, range)) return false;
    return !SURFACE_OCCLUDED(start, direction, range);
  }
  return !SURFACE_OCCLUDED(start, direction, vertex_distance - min(2.f * SurfaceOffset(distance(position, Camera())), 0.5f * vertex_distance));
}

// The light a reconnected vertex at `position` sends (`radiance`) as `surface` takes it: its lobe's base colour / pi x
// the cosine (RAB_SurfaceEvaluateBrdfPdf's share), at the primary surface ContactShade by the vertex's distance from
// the surface's ray start (PathTraceTexel's and ProbeTexel's ContactShade(first_distance), the traced RayT from
// TexelSurface's origin; ReuseTarget's from each start: rt_path.hlsli). C4 (step-2 ruling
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
  surface.behind = position.xyz - normal * SurfaceOffset(position.w);
  surface.normal = normal;
  surface.view_direction = normalize(Camera() - position.xyz);
  surface.albedo = 1.f;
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
// the library's pitch, b_u3d_1215 3.2); U9-0's lab kernel stores none. (u90-u95 are RT AO at Half Resolution's since R-1994;
// u100-u103 the Light Bounce's own ReSTIR GI passes'.)
RWStructuredBuffer<RTXDI_PackedPTReservoir> pt_reservoirs : register(u104);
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
// path tracer context: the bridge owns the loop and its Record* order (RTXDI FullSample's RAB_PathTrace form); every
// per-vertex rule is PathRadiance's own function (rt_path.hlsli: EscapedSky, KnownLight, SurfaceTransmittance, SunLit /
// SunReaches, UnseenLocalLights, PickTorchLight / PickLocalLight / LightReaches, AddUnseenLight; step-2 ruling C2), so a
// change there reaches this path too. Every light a path finds is one RIS candidate (RecordEmissiveLightSample: the
// screen's, previous frame's, radiance cache's or SHaRC's light where the path ends; RecordNeeLightSample: the sun and the
// local lights at a surface nobody saw; RecordEnvironmentMapLightSample: the sky). Path decisions take the replay sampler
// (its directions, pass-throughs and CACHE_RELEARN coins: a random replay walks the same path), the lights' picks the
// initial one (RTXDI's split, RestirPT.md:43-60). During a replay the context takes no light but the replayed path's
// (ShouldSampleNee false; emissive only at its last vertex) and the shift does the last bounce to an NEE light itself
// (HybridShift.hlsli:289-336). The path's end is R-1815's (PATH_SEGMENT): its last surface (RTXDI depth PT_LAST_SURFACE)
// takes its own sun and lights, then one more ray whose hit (depth PT_MAX_BOUNCE_DEPTH) takes only a known light and whose
// miss the sky; the path-end controls (tests only) end at the last surface with PATH_TAIL_SHARE's tail instead.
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
  // EscapedSky's first ray: SkyCalibration at the bounce texel's surface (PathTraceTexel's sky_calibration).
  const RAB_Surface start = ctx.GetIntersectionSurface();
  const float3 first_calibration = RAB_IsSurfaceValid(start) ? SkyCalibration(start.normal) : 1.f;
  // AddUnseenLight's: an initial path's first surface nobody saw and the light found past it.
  float3 radiance = 0.f;
  bool unseen = false;
  float3 unseen_position = 0.f;
  float3 unseen_normal = 0.f;
  float3 unseen_throughput = 1.f;
  float3 radiance_before = 0.f;
  float contact = 1.f;  // the first segment's ContactShade (AddUnseenLight takes the path without it, as PathRadiance's)
  [loop]
  while (ctx.GetBounceDepth() <= ctx.GetMaxPathBounce()) {
    ctx.BeginPathState();
    // PathRadiance's vertex the ray meets: RTXDI depth 2 is its vertex 0 (PathTracerState.hlsli:158; [OURS] 25).
    const uint vertex = ctx.GetBounceDepth() - 2u;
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
    ray.Origin = through ? from.behind : from.origin;
    ray.Direction = ray_sample.outDirection;
    ray.TMin = 0.f;
    ray.TMax = PtRange(from);
    TRACE_SURFACE(query, ray)
    const bool hit = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    // [OURS] 30 (U9-0): the context records a segment between surface points (RAB_GetSurfaceWorldPos): from `from`'s
    // position to the hit, its direction's lobe density for the pdf (a cosine lobe's base colour / pdf is the same in
    // every direction, so the throughput keeps its factor). Reason: a path surface's rays start 4 fp32 ulps off it
    // (LeavingOrigin: RTXPT's start, R-1941; FullSample's too, RAB_PathTracer.hlsli:146-159), but the bounce texel's leave
    // SurfaceOffset off the depth buffer's point (TexelSurface: RayOrigin, StartPast): with the traced ray's own start and
    // direction the shift's Jacobian and reconnection (from surface points, HybridShift.hlsli:80-111) would differ from
    // the initial path's by about offset / distance, so the identity shift (K-U9-0) would not return the stored target.
    // Traced first: the context's reconnection analysis reads the recorded segment (it reads no trace result,
    // InitialSamplingPathTracerContext.hlsli:60-122). Cost: the recorded pdf is the segment direction's, about
    // offset / distance from the drawn one's; it enters the shifts only (the throughput keeps its factor; emission and
    // NEE take MIS weight 1, InitialSamplingPathTracerContext.hlsli:176, RAB_GetMISWeightForNEE above). ContactShade is
    // measured from the ray's start, as the twin's (C4, below), not along this segment. The break below fires only at a
    // degenerate segment (step-2 ruling check N2). Bias rows: Q-U3d's `junction` mask (b_u3d_1215 5.6) and U9n's Q (the
    // equivalence cells guard the loop, not this row: step-2 ruling R8).
    SurfacePoint surface_point = (SurfacePoint)0;
    RAB_RayPayload payload = (RAB_RayPayload)0;
    RayDesc segment = ray;
    segment.Origin = from.position;
    if (hit) {
      const uint record_index = query.CommittedInstanceID() + query.CommittedGeometryIndex();
      // RTXPT's one point at the vertex, its face normal and error scale for the starts, as PathRadiance's (R-1974).
      surface_point = HitSurfacePoint(record_index, query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(),
                                      query.CommittedObjectToWorld3x4(), ray.Direction);
      payload.hit_distance = distance(surface_point.position, from.position);
      payload.normal = HitNormal(record_index, query.CommittedPrimitiveIndex(), ray.Direction, query.CommittedObjectToWorld3x4());
      payload.record_flags = records[record_index].z >> 16;
      segment.Direction = (surface_point.position - from.position) / max(payload.hit_distance, 1e-6f);
      ray_sample.outDirection = segment.Direction;
      ray_sample.outPdf = RAB_SurfaceEvaluateBrdfPdf(from, segment.Direction);
      ray_sample.brdfTimesNoL = from.albedo * ray_sample.outPdf;
      ctx.SetBrdfRaySample(ray_sample);
      // A hit behind `from`'s plane (segment pdf 0): no segment to record. A start off the surface along its normal
      // (a planar pixel's, LeavingOrigin's off a path surface) lies in front of that plane and the cosine draw keeps
      // n.dir >= 0, so this fires only where the start was moved toward the camera (RayOrigin's non-planar start,
      // StartPast) at a primary pixel whose (guide) normal faces away from the camera, or within fp32 rounding of a path
      // surface's plane. Rare edge pixels, not junctions.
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
      // EscapedSky at base throughput (the context holds the path's). dev: the sky sample's light is the base pixel's
      // calibration (SkyCalibration of its normal) when a shift reconnects to it (stored in the reservoir,
      // HybridShift.hlsli:131-143): smooth in the normal. Bias row: Q-U3d on a Path-Traced Ambient scene; if Q shows it,
      // U9n applies SkyCalibration at the receiver instead (RAB_GetPTSampleTargetPdfForSurface).
      float3 sky;
      if (EscapedSky(1.f, vertex, ray.Origin, ray.Direction, ray.TMax, first_calibration, through ? -from.normal : from.normal, shade.rgb, sky)
          && any(sky > 0.f)) {
        ctx.RecordEnvironmentMapLightSample(sky, from, random.initialRandomSamplerState);
        radiance += ctx.GetPathThroughput() * sky;
      }
      break;
    }
    // ContactShade on the first segment's light, by the hit's distance from the ray's start (PathTraceTexel's
    // ContactShade(first_distance), the RayT from TexelSurface's origin: rt_path.hlsli PathTraceTexel / ProbeTexel; at
    // the primary surface `ray.Origin` is `from.origin`, no pass-through there), before the context records the vertex:
    // the replay's prefix throughput (HybridShiftPathTracerContext.hlsli:174) holds it too. C4 (step-2 ruling check N1):
    // not the recorded segment's length from the surface point ([OURS] 30's), which made contacts brighter than the
    // twin's (+13 % at 20 m, +35 % at 50 m view depth); distance(), not CommittedRayT():
    // RAB_GetPTSampleTargetPdfForSurface recomputes this expression from the stored hit and origin, and CommittedRayT()
    // differs from it by about ulp(world position) / RayT. Not in the furnace (ProbeTexel's 1 there: K1's closed form
    // has no contact factor).
#if defined(PATH_PROBE)
    if (RAB_IsSurfaceValid(from) && !ProbeFurnace()) {
      contact = ContactShade(distance(surface_point.position, from.origin));
      ctx.MultiplyPathThroughput(contact);
    }
#else
    if (RAB_IsSurfaceValid(from)) {
      contact = ContactShade(distance(surface_point.position, from.origin));
      ctx.MultiplyPathThroughput(contact);
    }
#endif
    RAB_Surface surface = RAB_EmptySurface();
    surface.position = surface_point.position;
    surface.origin = LeavingOrigin(surface_point.position, surface_point.face_normal, surface_point.error_scale);
    surface.behind = LeavingOrigin(surface_point.position, -surface_point.face_normal, surface_point.error_scale);
    surface.normal = payload.normal;
    surface.view_direction = -segment.Direction;
#if defined(PATH_PROBE)
    if (ProbeFurnace()) {
      // K-U9-0's furnace (rt_pt_bridge_lab.cs_6_5.hlsl sets probe_running): rt_path.hlsli PROBE_FURNACE's, every
      // surface albedo a emitting a x E (E = 1); no screen, cache, sky, sun, local lights or pass-through.
      surface.albedo = FurnaceAlbedo();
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
    surface.transmittance = SurfaceTransmittance(payload.record_flags);
    // CACHE_RELEARN's coin (PathRadiance's; never at R-1815's extra segment: RELEARN_VERTEX_AND), on the replay sampler:
    // a replay takes the same.
    // dev: whether the screen's or cache's light ends the path hangs on the incoming segment's length (CacheCellSize,
    // SHaRC's voxel) and that coin; a reconnection at rcVertexLength 2 reuses the stored light and never re-asks the
    // gate (R-938's CacheReach adds distance to it). Bias row: Q-U3d near walls (short segments).
    const bool relearn = RELEARN_VERTEX_AND RTXDI_GetNextRandom(random.replayRandomSamplerState) < CACHE_RELEARN;
    // KnownLight's gate with PathRadiance's probe macro (PROBE_SCREEN at the vertex; true in a player's helper);
    // K-U9-0's equivalence cell at PROBE_REFERENCE (no screen, no cache) needs both (step-2 ruling F1 / C1, its check N3).
    float3 light_there;
    const uint known = KnownLight(surface.position, surface.normal, query.CommittedRayT(), PROBE_SCREEN(vertex), relearn, light_there);
    if (known == KNOWN_NONE) {
#if defined(PATH_SEGMENT)
      // R-1815's extra segment's hit (past the last surface): no known light, nothing (no NEE, no emission, no next ray).
      if (ctx.GetBounceDepth() > PT_LAST_SURFACE) break;
#endif
      surface.albedo = HitAlbedo(surface.position, surface.normal);
    }
    ctx.RecordPathIntersection(surface);
    if (ctx.IsPathTerminated()) break;
    if (known != KNOWN_NONE) {
      // The light the screen (or the caches) knows leaving it: the path ends there.
      if (ctx.ShouldSampleEmissiveSurfaces()) ctx.RecordEmissiveLightSample(light_there, from, random.initialRandomSamplerState);
      radiance += ctx.GetPathThroughput() * light_there;
      break;
    }
    if (!unseen && UNSEEN_KEPT(vertex)) {
      unseen = true;
      unseen_position = surface.position;
      unseen_normal = surface.normal;
      unseen_throughput = ctx.GetPathThroughput();
      radiance_before = radiance;
    }
    if (ctx.ShouldSampleNee()) {
      // UnseenLight's light, each its own candidate with its own light index: the sun (SunLit with its shadow ray)
      const float3 sun_light = SunLit(surface.origin, surface.behind, surface.normal, surface.albedo, surface.transmittance, -1.f);
      if (any(sun_light > 0.f)) {
        ctx.RecordNeeLightSample(PtLightData(PT_SUN_LIGHT), sun_light, 1.f, RAB_SurfaceEvaluateBrdfPdf(surface, sun[uint2(0, 0)].xyz),
                                 RAB_SamplePolymorphicLight((RAB_LightInfo)PT_SUN_LIGHT, surface, 0.f), random.initialRandomSamplerState);
        radiance += ctx.GetPathThroughput() * sun_light;
      }
      // and, where UnseenLocalLights, TorchLight's in NEE's form: TORCH_REGIR's pick (its ReGIR cell built on the coherent
      // sampler, as FullSample's NEE does: RAB_PathTracer.hlsli:305-321, :355 pass initialCoherentRandomSamplerState as
      // RTXDI_SampleLightsForSurface's tile sampler; TorchLight builds it on its one sampler), else LocalLights' LOCAL_LIGHT_PICKS
      // picks (each 1 / LOCAL_LIGHT_PICKS of its light); a light's odds the inverse of its factor.
      if (UnseenLocalLights()) {
        const uint picks = TORCH_REGIR ? 1u : LOCAL_LIGHT_PICKS;
        [loop]
        for (uint pick_number = 0u; pick_number < picks; ++pick_number) {
          LightPick pick;
          float factor = 0.f;
          if (TORCH_REGIR) {
            const RabRegirSurface at = {surface.origin, surface.normal};
            const RTXDI_LocalLightSelectionContext cell = RTXDI_InitializeLocalLightSelectionContextReGIRRIS(
                random.initialCoherentRandomSamplerState, RegirLights(), (RTXDI_RISBufferSegmentParameters)0, regir, at);
            pick = PickTorchLight(cell, surface.origin, surface.normal, random.initialRandomSamplerState);
            factor = pick.weight;
          } else {
            float total;
            pick = PickLocalLight(surface.origin, surface.normal, RTXDI_GetNextRandom(random.initialRandomSamplerState), total);
            if (pick.weight > 0.f) factor = total / (pick.weight * (float)LOCAL_LIGHT_PICKS);
          }
          if (!(factor > 0.f) || !LightReaches(surface.origin, pick.direction, pick.light_distance)) continue;
          RAB_LightSample light_sample = RAB_EmptyLightSample();
          light_sample.position = lights[pick.index].xyz;
          light_sample.radiance = pick.arriving;
          light_sample.light = pick.index;
          const float3 local_light = RAB_GetReflectedBsdfRadianceForSurface(light_sample.position, light_sample.radiance, surface) * factor;
          ctx.RecordNeeLightSample(PtLightData(pick.index), local_light, 1.f / factor,
                                   RAB_SurfaceEvaluateBrdfPdf(surface, normalize(light_sample.position - surface.position)), light_sample,
                                   random.initialRandomSamplerState);
          radiance += ctx.GetPathThroughput() * local_light;
        }
      }
    }
#if !defined(PATH_SEGMENT)
    if (ctx.GetBounceDepth() >= PT_LAST_SURFACE) {
      // The path-end controls' last vertex (tests only): PATH_TAIL_SHARE of hab's open shade (base colour x KeptShade) as
      // the light leaving it, no ray past it.
      const float3 tail = surface.albedo * shade.rgb * PATH_TAIL_SHARE;
      if (any(tail > 0.f)) {
        if (ctx.ShouldSampleEmissiveSurfaces()) ctx.RecordEmissiveLightSample(tail, from, random.initialRandomSamplerState);
        radiance += ctx.GetPathThroughput() * tail;
      }
      break;
    }
#endif
    ctx.IncreaseBounceDepth();
  }
  // The radiance cache learns from initial paths only (a replay re-walks a neighbour's path), on PathRadiance's terms
  // (R-1953 S1): its throughput gate and its light without the first segment's ContactShade (PathTraceTexel applies that
  // after PathRadiance, rt_path.hlsli PathTraceTexel), so the context's throughput and light are divided by it. [OURS] 32:
  // where it is 0 (a hit at distance 0 from the ray's start) the bridge's path holds no light to learn from and no add
  // is made, PathRadiance's would add there; reason: nothing to divide by, and only that degenerate hit differs.
  if (initial && contact > 0.f) {
    AddUnseenLight(unseen, shade.w, unseen_position, unseen_normal, unseen_throughput / contact, radiance / contact, radiance_before / contact);
  }
}

#else
#error "ReSTIR PT's bridge: the unified mode's builds only (-D UNIFIED_PT)"
#endif  // UNIFIED_PT

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RTXDI_PT_BRIDGE_HLSLI_
