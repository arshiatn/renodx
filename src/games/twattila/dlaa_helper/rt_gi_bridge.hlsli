/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// ReSTIR GI in RTXDI's own form (R-2377): the bridge between RTXDI-Library's GI passes and the Light Bounce's texels, for
// rt_gi_temporal, rt_gi_spatial and rt_gi_final. The passes and their settings are RTXPT 1.9.0's, but for the bright spots (RTX
// Remix's filter in rt_gi_final) [REF Rtxpt\RTXDI\GITemporalResampling.hlsl, GISpatialResampling.hlsl, GIFinalShading.hlsl,
// RtxdiApplicationSettings.cpp:80-112], and with GI_EXACT_WEIGHTS for the weights (RAB_GetGISampleTargetPdfForSurface):
//   paths (rt_path.hlsli PathTraceTexel, GI_RTXDI) -> each texel's initial sample (reuse_samples / reuse_data, set 1 - REUSE_SET)
//   temporal -> array 0 (with last frame's array 1), and Reflection Reuse's reservoirs (set REUSE_SET)
//   spatial  -> array 1 (next frame's history)
//   final    -> the bounce: a visibility ray, the bright spots' filter, the initial sample back in by MIS
// The other picks of the ReSTIR rows run rt_path.hlsli's fused reuse as before. NVIDIA's RTXDI-Library 3.2 (NVIDIA RTX SDKs
// License), included unmodified. This software contains source code provided by NVIDIA Corporation.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_GI_BRIDGE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_GI_BRIDGE_HLSLI_

#define FADE_NUMBER_KEPT  // rt_scene.hlsli
#include "./rt_path.hlsli"
#if defined(CONTROL_TEMPORAL_U58)
#error "CONTROL_TEMPORAL_*: they keep the rays' origins at u58 alone, which RTXDI's form does not read: a tree before R-2377"
#endif

// The bias correction of the temporal and spatial passes: Basic, RTXPT's mode; with GI_BIAS_RAYTRACED (Balanced ReSTIR Light: Ray
// Traced) RTXDI's ray-traced one, a visibility ray for each candidate the chosen sample is weighed against.
#if defined(GI_BIAS_RAYTRACED)
#define RTXDI_GI_ALLOWED_BIAS_CORRECTION RTXDI_BIAS_CORRECTION_RAY_TRACED
#else
#define RTXDI_GI_ALLOWED_BIAS_CORRECTION RTXDI_BIAS_CORRECTION_BASIC
#endif
#include "Rtxdi/GI/ReSTIRGIParameters.h"
#include "Rtxdi/Utils/Math.hlsli"
#include "Rtxdi/Utils/RandomSamplerState.hlsli"

// xy: pixels to where each pixel was last frame, without the jitter (GI_OBJECT_MOTION); z: last frame's view depth less this one's (GI_OBJECT_DEPTH).
Texture2D<float4> render_motion : register(t16);
Texture2D<float4> guide_specular_albedo : register(t28);  // Ray Reconstruction's specular albedo guide (0 from an add-on without it)
RWTexture2D<uint2> gi_surfaces[2] : register(u100);  // PackGiSurface's; two sets as surface_origins, this frame's at REUSE_SET
RWStructuredBuffer<RTXDI_PackedGIReservoir> gi_reservoirs : register(u102);
RWBuffer<float2> gi_offsets : register(u103);  // GI's own plain low-discrepancy offsets (DI's table is stratified)
#define RTXDI_GI_RESERVOIR_BUFFER gi_reservoirs
#define RTXDI_NEIGHBOR_OFFSETS_BUFFER gi_offsets
#include "Rtxdi/GI/Reservoir.hlsli"

// The number that let a sample's path past the things that fade goes with the sample, and every ray that asks for the sample takes it
// [NV: Lin et al. 2022, "Generalized Resampled Importance Sampling", 7.4 (ReSTIR GI is the reconnection at the first hit), 7.6 (it takes
// the path's random picks over), 8.2 (the reservoir holds what the move needs)]. In the field RTXDI leaves to the application
// [NV: GI\Reservoir.hlsli:62-65]; its 16 bits tell the mask's n / 256 from every share of 255. [OURS OP-543: the paper's picks are lobes,
// not things that fade.]
static uint gi_own_fade = 0u;     // the pass's input's
static uint gi_loaded_fade = 0u;  // the reservoir's loaded last
static uint gi_fade = 0u;         // the chosen sample's
#if defined(GI_EXACT_WEIGHTS)
static float3 gi_normal = 0.f;    // the chosen sample's, its lit side
#endif
static bool gi_own_next = false;  // the library merges its input next, before any it loaded
uint GiFadeBits(float number) { return (uint)(number * 65536.f) << 16; }
float GiFadeOf(uint bits) { return (float)(bits >> 16) / 65536.f; }

// The library's load and merge under these names in its two resampling files (rt_gi_temporal, rt_gi_spatial). It loads a reservoir right
// before it merges it, but the temporal one before the input: gi_own_next.
RTXDI_GIReservoir GiLoadReservoir(RTXDI_ReservoirBufferParameters parameters, uint2 position, uint reservoir_array) {
  return RTXDI_LoadGIReservoir(parameters, position, reservoir_array, gi_loaded_fade);
}
bool GiCombineReservoirs(inout RTXDI_GIReservoir reservoir, const RTXDI_GIReservoir added, float random, float target) {
  const bool taken = RTXDI_CombineGIReservoirs(reservoir, added, random, target);
  if (taken) gi_fade = gi_own_next ? gi_own_fade : gi_loaded_fade;
#if defined(GI_EXACT_WEIGHTS)
  if (taken) gi_normal = added.normal;
#endif
  gi_own_next = false;
  return taken;
}

// rt_d3d12.hpp GiPass: the library's parameter blocks as rtxdi::ReSTIRGIContext gives them.
cbuffer GiPass : register(b2) {
  RTXDI_GITemporalResamplingParameters gi_temporal;
  RTXDI_GISpatialResamplingParameters gi_spatial;  // samplingRadius in bounce texels
  uint gi_block_row_pitch;
  uint gi_array_pitch;
  float gi_boil_strength;  // on the bounce's reservoirs; 0: none, but NRD Exact Light's: RTXDI's .2 (tests alone bring RTXPT's .35)
  uint gi_roles;           // rt_reuse_bits.h GI_*; the neighbour offsets' mask from bit 16
};
#define GI_ARRAY(role) (((gi_roles & (role)) != 0u) ? 1u : 0u)

// [OURS: NVIDIA's target is the light off both lobes (RTXPT RtxdiApplicationBridge.hlsli:797-805, Eval), so a metal's, whose
// diffuse albedo is 0, is not 0. Exactly that can not be done here: the bounce is the diffuse light alone (GiLobe), kept without
// its albedo; a target of 0 left a metal's or black texel's bounce, and what the denoiser spreads from it, at 0. Any floor over 0
// gives the same mean (a factor of the whole target cancels); 0.01 lies under the diffuse albedo of real surfaces, so that only
// a texel or a channel without one takes it.]
static const float GI_ALBEDO_MIN = 0.01f;

struct RAB_Surface {
  float3 position;  // where its rays start: RTXPT's own receiver point [REF RtxdiApplicationBridge.hlsli:298-304]
  float depth;      // its view depth in its own frame; 0: no surface
  float3 normal;
  float roughness;
  float3 albedo;  // diffuse
  float specular;  // the specular albedo's luminance
  float transmittance;  // the share of its light that goes through: a sheet's, else 0
  float3 behind;        // a sheet's alone: where its rays to what lies behind it start
  DrawnFace face;  // its drawn triangle; with one `position` is its place (rt_scene.hlsli RayStart)
#if defined(GI_BIAS_RAYTRACED)
  bool moved;  // SurfaceMoved; this frame's surface alone
  float4 place;  // where last frame showed it (its distance in w); last frame's surface alone
#endif
};
typedef RAB_Surface RAB_Material;

RAB_Surface RAB_EmptySurface() {
  return (RAB_Surface)0;
}
bool RAB_IsSurfaceValid(RAB_Surface surface) {
  return surface.depth > 0.f;
}
float3 RAB_GetSurfaceNormal(RAB_Surface surface) {
  return surface.normal;
}
float RAB_GetSurfaceLinearDepth(RAB_Surface surface) {
  return surface.depth;
}
float3 RAB_GetSurfaceWorldPos(RAB_Surface surface) {
  return GlobalPlace(surface.position);  // the reservoirs' frame
}
RAB_Material RAB_GetMaterial(RAB_Surface surface) {
  return surface;
}

// The normal; the diffuse albedo in 7, 7 and 6 bits, the roughness and the specular albedo's luminance in 6 each: they only weigh one
// sample against another and meet RAB_AreMaterialsSimilar's thresholds, the bounce is shaded without them.
uint2 PackGiSurface(float3 normal, float3 albedo, float roughness, float specular) {
  const uint3 colour = uint3(round(saturate(albedo) * float3(127.f, 127.f, 63.f)));
  const uint2 lobes = uint2(round(saturate(float2(roughness, specular)) * 63.f));
  return uint2(OctahedralEncode(normal), colour.r | (colour.g << 7) | (colour.b << 14) | (lobes.x << 20) | (lobes.y << 26));
}

// `start`: surface_origins' (w 0: the sky).
RAB_Surface GiSurface(float4 start, uint2 packed, DrawnFace face, bool previous) {
  RAB_Surface surface = RAB_EmptySurface();
  if (start.w <= 0.f) return surface;
  surface.position = start.xyz;
  surface.depth = previous ? ClipOf(start.xyz, previous_view_projection).w : ClipOf(start.xyz, view_projection).w;
  surface.normal = OctahedralDecode(packed.x);
  surface.albedo = max(float3(packed.y & 127u, (packed.y >> 7) & 127u, (packed.y >> 14) & 63u) / float3(127.f, 127.f, 63.f), GI_ALBEDO_MIN);
  surface.roughness = float((packed.y >> 20) & 63u) / 63.f;
  surface.specular = float(packed.y >> 26) / 63.f;
  surface.face = face;
  return surface;
}

// The pixel a texel shows.
uint2 GiShownPixel(uint2 texel) { return min(texel * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u); }

// `surface` with the back a sheet has, by the share its paths wrote beside their start (PathTraceTexel: `start`'s w - 1): last frame's
// surface has last frame's share. [NV: RTX Remix a437ee8 RtxdiApplicationBridge.slangh:1444-1482, the surface of either frame with its transmission.]
RAB_Surface GiWithBack(RAB_Surface surface, uint2 texel, float4 start, bool previous) {
  if (start.w <= 1.f) return surface;
  surface.transmittance = start.w - 1.f;
  surface.behind = previous ? StartBehind(KeptPosition(GiShownPixel(texel)), surface.face, surface.normal, previous_view_projection[1], previous_view_projection[3])
                            : StartBehind(positions[GiShownPixel(texel)], surface.face, surface.normal, view_projection[1], view_projection[3]);
  return surface;
}

RAB_Surface RAB_GetGBufferSurface(int2 texel, bool previous) {
  if (any(texel < 0) || any(texel >= int2(bounce_width, bounce_height))) return RAB_EmptySurface();
  const uint set = previous ? 1u - REUSE_SET : REUSE_SET;
  const float4 start = surface_origins[set][texel];
  const int2 pixel = int2(GiShownPixel(uint2(texel)));
  // Last frame's in Basic too: its target there is asked in every mode [NV: RTXDI-Library GI\TemporalResampling.hlsli:183-208; RTXDI FullSample
  // RAB_Surface.hlsli:128].
  DrawnFace face;
  if (previous) {
    face = FaceBefore(pixel);
  } else {
    face = DrawnFaceAt(pixel, start);
  }
  RAB_Surface surface = GiWithBack(GiSurface(previous ? MovedPlace(start, history_step) : start, gi_surfaces[set][texel], face, previous), uint2(texel), start, previous);
#if defined(GI_BIAS_RAYTRACED)
  if (previous) surface.place = KeptPosition(pixel);
#endif
  return surface;
}

int2 RAB_ClampSamplePositionIntoView(int2 texel, bool previous) {
  return clamp(texel, 0, int2(bounce_width, bounce_height) - 1);
}

// RTXPT's thresholds [REF RtxdiApplicationBridge.hlsli:719-738], its specular reflectivity the guide's. Its plane hash is always 0
// there (GBufferHelpers.hlsli:412): nothing to compare.
bool RAB_AreMaterialsSimilar(RAB_Material a, RAB_Material b) {
  return RTXDI_CompareRelativeDifference(a.roughness, b.roughness, 0.5f) && abs(a.specular - b.specular) <= 0.25f
         && abs(Luminance(a.albedo) - Luminance(b.albedo)) <= 0.25f;
}

// The light a surface's lobes send on from `direction`, its cosine in it: the diffuse one, Lambert's albedo / pi, a sheet's on both its sides
// [REF RtxdiApplicationBridge.hlsli:797-805: Eval's diffuse transmission is in the target].
// [OURS: ATN Q1: the game applies the Light Bounce as diffuse light; the reflections trace the specular lobe.]
float3 GiLobe(RAB_Surface surface, float3 direction) {
  if (UnderFace(FaceToward(surface.face, surface.normal, direction, surface.transmittance), direction)) return 0.f;
  return surface.albedo * (saturate(SideCosine(surface.normal, direction, surface.transmittance)) / RTXDI_PI);
}

// Where a surface's ray toward `way` starts: a sheet's from the side it leaves on [REF RtxdiApplicationBridge.hlsli:572-590].
float3 GiStart(RAB_Surface surface, float3 way) {
  return (surface.transmittance > 0.f && dot(way, surface.normal) < 0.f) ? surface.behind : surface.position;
}

// The way from that start to a sample.
float3 GiToSample(RAB_Surface surface, float3 sample_position) {
  const float3 place = EyePlace(sample_position);
  return place - GiStart(surface, place - surface.behind);
}

// A sample of the sky, not of a surface: placed kMaxSceneDistance along its ray (rt_path.hlsli GI_SKY_DISTANCE). [OURS: a tenth
// of it for the way from the pixel that found it; a surface may stand 45 km off: what was seen stays in the rays (R-2508), so the
// scene reaches farther than one view does.]
bool GiSampleIsSky(float sample_distance) {
  return sample_distance > 0.9f * GI_SKY_DISTANCE;
}

// A sample's light as it arrives at `surface`. The sky's, stored by its direction alone [REF RTXPT PathTracer.hlsli:256-275], by the
// receiver's own SkyCalibration (the game's ambient at its normal). 0 from a surface past the receiver's reach, for its own rays
// bring the sky from there [OURS: rt_path.hlsli ReuseTarget's rule; NVIDIA's paths have no reach]. Every other sample's arrives
// whole, also from right beside the receiver, as NVIDIA's.
float3 GiLightAt(RAB_Surface surface, float3 light, float sample_distance) {
  if (GiSampleIsSky(sample_distance)) return light * SkyCalibration(surface.normal);
  return (sample_distance > FirstRange()) ? 0.f : light;
}
// `GiLightAt` through the game's haze on the way to this surface, each reader's own: the reservoirs keep the light clear [NV: what is left
// of the light on a part stands in the target function, Lin et al. 2021, Volumetric ReSTIR; ReSTIR course 2023, 6.7]. A black sample with
// haze before it still brings light. Not for rt_gi_temporal.hlsl's copy: the reflections put the haze on that light themselves.
float3 GiLightShown(RAB_Surface surface, float3 light, float3 direction, float sample_distance) {
  const float3 start = GiStart(surface, direction);
  if (surface.transmittance > 0.f && dot(surface.normal, direction) < 0.f) surface.normal = -surface.normal;  // the sky on the side it falls on
  const float3 there = GiLightAt(surface, light, sample_distance);
  if (GiSampleIsSky(sample_distance) || sample_distance > FirstRange()) return there;
  return ThroughFog(there, start, start + direction * sample_distance);
}

// How far before its sample a visibility ray ends, in metres [REF RTXDI Samples\FullSample\Shaders\LightingPasses\
// RtxdiApplicationBridge\RAB_VisibilityTest.hlsli:19-31 and :82-84, GetFinalVisibility: twice its offset of 0.01]. RTXPT's 1e-4 m
// (RtxdiPass.h:77) is under the hit distance's own error on a large triangle: such a ray meets the sample's own surface
// (test/tw_rt_gi part 2: 6 % of the light lost under a 3 km ceiling).
static const float GI_VISIBILITY_END = 0.02f;

// Whether the light of a sample reaches a surface: as the paths that found it, no surface before it, for the sky no surface within reach
// and no grass beside the start. `offset`: where its ray begins at a drawn place (REUSE_RAY_OFFSET, SHADE_RAY_OFFSET). A flat soldier's own card
// is passed over where the ray leaves him and where it ends on him, by the sample's stored normal (rt_scene.hlsli EndOn).
bool GiSampleVisible(RAB_Surface surface, float3 sample_position, float3 sample_normal, float offset) {
  KnowSoldier(surface.face);
  start_card = surface.face.soldier - 1u;
  const float3 to_sample = GiToSample(surface, sample_position);
  const float sample_distance = length(to_sample);
  float3 direction = to_sample / sample_distance;
  const float3 start = RayStart(GiStart(surface, direction), surface.face, direction);
  const float begin = RayBegin(surface.face, offset);
  if (GiSampleIsSky(sample_distance)) {  // a direction, not a point: as it was drawn
    return !SURFACE_OCCLUDED_FROM(start, direction, begin, FirstRange()) && FirstSkyOpen(start, direction, FirstRange(), begin);
  }
  float reach = sample_distance;
  if (any(surface.face.normal != 0.f)) {  // aimed again from where the ray leaves
    direction = EyePlace(sample_position) - start;
    reach = length(direction);
    direction /= max(reach, 1e-6f);
  }
  EndOn(EyePlace(sample_position), sample_normal);
  const bool blocked = SURFACE_OCCLUDED_FROM(start, direction, begin, max(begin, reach - GI_VISIBILITY_END * UnitsPerMetre()));
  ends_on_card = false;
  return !blocked;
}
#if defined(GI_BIAS_RAYTRACED)
// RAB_GetConservativeVisibility and RAB_GetTemporalConservativeVisibility with the sample's normal, which the library's calls leave out: the
// passes name them so round its resampling, by the reservoir those calls ask for (GI\SpatialResampling.hlsli:159, GI\TemporalResampling.hlsli:195).
bool GiVisible(RAB_Surface surface, float3 sample_position, float3 sample_normal) {
  // Asked for the chosen sample alone, after the last merge.
  fade_number = GiFadeOf(gi_fade);
  return GiSampleVisible(surface, sample_position, sample_normal, REUSE_RAY_OFFSET);
}
// The rule of RTX Remix's direct light without last frame's scene [REF dxvk-remix src/dxvk/shaders/rtx/algorithm/rtxdi/
// RtxdiApplicationBridge.slangh:1026-1049 RAB_GetSurfaceForTemporalBiasCorrection; pass/rtxdi/rtxdi_temporal_reuse.comp.slang:93 alone
// sets hasStaticObjectMotion, its GI pass, restir_gi_temporal_reuse.comp.slang, does not]: a still surface asks from last frame's
// position, a moving one from this frame's, for at its last position its own body now blocks the ray (test/tw_rt_gi part 15), its
// target there too (RAB_GetGISampleTargetPdfForSurface, asked for the same history right before) [REF the same function's callers: Remix's
// RTXDI, ResamplingFunctions.slangh:1324-1329]. From
// this frame's position for every surface (RTXPT's, RtxdiApplicationBridge.hlsli:814-819) a tenth of the light beside a plate stays
// lost (part 14: 0.88 at its edge). Moved: by its own motion (SurfaceMoved, this pixel's), or gone from its place (SurfaceGone, the
// history's own surface: a place just uncovered has not moved).
static RAB_Surface gi_today;       // the pass's own texel's, set by its main
static bool gi_history_moved;  // the history whose target was asked for last
bool GiVisibleTemporal(RAB_Surface surface, RAB_Surface previous_surface, float3 sample_position, float3 sample_normal) {
  // Asked for the chosen sample alone, after the last merge.
  fade_number = GiFadeOf(gi_fade);
  if (gi_history_moved) return GiSampleVisible(surface, sample_position, sample_normal, REUSE_RAY_OFFSET);
  return GiSampleVisible(previous_surface, sample_position, sample_normal, REUSE_RAY_OFFSET);
}
#endif

// [REF RtxdiApplicationBridge.hlsli:797-803: the luminance of the reflected light.]
// With GI_EXACT_WEIGHTS (NRD Exact Light, beside the ray-traced bias correction) the chosen sample's weight at another surface than the
// pass's own is its light there x the Jacobian of the move to it, 0 where the sample turns its back: RTXDI's rule for ReSTIR PT, the merge's
// Jacobian whole beside it (RAB_ValidateGISampleWithJacobian) [NV: RTXDI-Library Include\Rtxdi\PT\SpatialResampling.hlsli:199-216, :261-284,
// PT\TemporalResampling.hlsli:342-359; Lin et al. 2022, "Generalized Resampled Importance Sampling", (35), (36)]. RTXDI's GI passes ask for
// the light alone, and their ray ends just before the sample: a pixel behind a thin sheet then counts as one that could have found the lit
// side, and beside walls without thickness, leaves, cloth and sails up to a quarter of the light is gone (NVIDIA's plain room with cloth).
// [OURS: the join. NVIDIA's programs run these GI passes with the plain weight and limits (RTXPT RtxdiApplicationBridge.hlsli:785-795,
// FullSample RAB_SpatialHelpers.hlsli:37-48, RTX Remix ResamplingFunctions.slangh:1515-1541).]
float RAB_GetGISampleTargetPdfForSurface(float3 sample_position, float3 sample_radiance, RAB_Surface surface) {
#if defined(GI_EXACT_WEIGHTS)
  const float jacobian = (any(surface.position != gi_today.position)
                              ? RTXDI_CalculateJacobian(RAB_GetSurfaceWorldPos(surface), RAB_GetSurfaceWorldPos(gi_today), sample_position, gi_normal)
                              : 1.f);
#endif
#if defined(GI_BIAS_RAYTRACED)
  if (surface.place.w > 0.f) {  // last frame's surface
    gi_history_moved = gi_today.moved || SurfaceGone(surface.place, surface.position, surface.face);
    if (gi_history_moved) {  // this frame's place, triangle and material, last frame's normal: RTX Remix's
      surface.position = gi_today.position;
      surface.behind = gi_today.behind;
      surface.transmittance = gi_today.transmittance;
      surface.face = gi_today.face;
      surface.albedo = gi_today.albedo;
    }
  }
#endif
  const float3 to_sample = GiToSample(surface, sample_position);
  const float sample_distance = length(to_sample);
  return
#if defined(GI_EXACT_WEIGHTS)
      jacobian *  // over the whole target, the haze's own light with it: (35)
#endif
      max(0.f, Luminance(GiLobe(surface, to_sample / sample_distance) * GiLightShown(surface, sample_radiance, to_sample / sample_distance, sample_distance)));
}

// RTXPT's limits [REF RtxdiApplicationBridge.hlsli:785-795]. With GI_EXACT_WEIGHTS none, and a neighbour whose sample turns its back stays
// in the count with light 0, as in ReSTIR PT, whose weights hold the Jacobian [NV: PT\SpatialResampling.hlsli:199-221]; with the Jacobian in
// the weights and RTXPT's limits together every corner came out 6 to 12 % too bright.
bool RAB_ValidateGISampleWithJacobian(inout float jacobian) {
#if defined(GI_EXACT_WEIGHTS)
  return true;
#else
  if (jacobian > 10.f || jacobian < 0.1f) return false;
  jacobian = clamp(jacobian, 1.f / 3.f, 3.f);
  return true;
#endif
}

// RTXPT's motion vector for a texel's surface: xy in texels, without the jitter, z the change of its view depth, 0 behind last frame's
// camera [REF SampleConstantBuffer.h:116-132 ComputeMotionVector]. The add-on's motion, the objects' own in it, their own change of
// depth too; the camera's alone where a request has none, or none with a depth.
float3 GiMotion(uint2 texel, RAB_Surface surface) {
  const float3 shared_motion = render_motion[min(texel * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)].xyz;
  const float depth_before = ((gi_roles & GI_OBJECT_DEPTH) != 0u) ? (surface.depth + shared_motion.z) : ClipOf(surface.position, previous_view_projection).w;
  if (depth_before <= 0.f) return 0.f;
  const float2 moved = ((gi_roles & GI_OBJECT_MOTION) != 0u)
                           ? shared_motion.xy
                           : UnshearedScreen(surface.position, previous_view_projection) - UnshearedScreen(surface.position, view_projection);
  return float3(moved / (float)bounce_scale, depth_before - surface.depth);
}

#if defined(GI_BIAS_RAYTRACED)
#define SURFACE_GAME_MOTION ((gi_roles & GI_OBJECT_MOTION) != 0u)
#define SURFACE_GAME_DEPTH  ((gi_roles & GI_OBJECT_DEPTH) != 0u)
#include "./rt_surface_moved.hlsli"
#endif

RTXDI_ReservoirBufferParameters GiReservoirParameters() {
  RTXDI_ReservoirBufferParameters parameters = (RTXDI_ReservoirBufferParameters)0;
  parameters.reservoirBlockRowPitch = gi_block_row_pitch;
  parameters.reservoirArrayPitch = gi_array_pitch;
  return parameters;
}

// The pixel of a reservoir's place, half as wide with a field [NV: RTXDI FullSample GI/TemporalResampling.hlsl:36-42].
uint2 GiPixel(uint2 reservoir_position) { return RTXDI_ReservoirPosToPixelPos(reservoir_position, bounce_field); }

RTXDI_RuntimeParameters GiRuntimeParameters() {
  RTXDI_RuntimeParameters parameters = (RTXDI_RuntimeParameters)0;
  parameters.neighborOffsetMask = gi_roles >> 16;
  parameters.frameIndex = frame;
  parameters.activeCheckerboardField = bounce_field;
  return parameters;
}

// One seed rule for every helper pass (rt_rtxdi_bridge.hlsli RabSampler's).
RTXDI_RandomSamplerState GiSampler(uint2 texel, uint dimension) {
#if defined(NOISE_SEED_TERM)
  dimension ^= noise_seed * 0x9E3779B9u;  // a harness seed (lab builds)
#endif
  return RTXDI_CreateRandomSamplerFromDirectSeed(Pcg4d(uint4(texel, frame, dimension)).y, 0u);
}

// The path's own sample as the paths stored it (PathTraceTexel, GI_RTXDI).
RTXDI_GIReservoir GiInitialReservoir(uint2 texel) {
  const uint set = 1u - REUSE_SET;
  const Reservoir traced = LoadReservoir(reuse_samples[set], reuse_data[set], texel);
  if (!(traced.weight > 0.f)) return RTXDI_EmptyGIReservoir();
  return RTXDI_MakeGIReservoir(traced.hit, traced.hit_normal, traced.light, 1.f / traced.weight);
}

// A non-finite reservoir is stored empty: resampling would spread it over the screen [REF RTXPT GITemporalResampling.hlsl's
// c_SanitizeOutput, off there].
void StoreGiReservoir(RTXDI_GIReservoir reservoir, uint2 texel, uint role) {
  if (!all(isfinite(float4(reservoir.position, reservoir.weightSum))) || !all(isfinite(reservoir.radiance)) || !all(isfinite(reservoir.normal))) {
    reservoir = RTXDI_EmptyGIReservoir();
  }
  RTXDI_StoreGIReservoir(reservoir, gi_fade, GiReservoirParameters(), texel, GI_ARRAY(role));
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_GI_BRIDGE_HLSLI_
