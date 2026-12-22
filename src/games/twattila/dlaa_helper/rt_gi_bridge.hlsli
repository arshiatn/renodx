/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// ReSTIR GI in RTXDI's own form (R-2377): the bridge between RTXDI-Library's GI passes and the Light Bounce's texels, for
// rt_gi_temporal, rt_gi_spatial and rt_gi_final. The passes and their settings are RTXPT 1.9.0's [REF Rtxpt\RTXDI\
// GITemporalResampling.hlsl, GISpatialResampling.hlsl, GIFinalShading.hlsl, RtxdiApplicationSettings.cpp:80-112]:
//   paths (rt_path.hlsli PathTraceTexel, GI_RTXDI) -> each texel's initial sample (reuse_samples / reuse_data, set 1 - REUSE_SET)
//   temporal -> array 0 (with last frame's array 1; the boiling filter), and Reflection Reuse's reservoirs (set REUSE_SET)
//   spatial  -> array 1 (next frame's history)
//   final    -> the bounce: a visibility ray, the initial sample back in by MIS
// The other picks of the ReSTIR rows run rt_path.hlsli's fused reuse as before. NVIDIA's RTXDI-Library 3.2 (NVIDIA RTX SDKs
// License), included unmodified. This software contains source code provided by NVIDIA Corporation.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_GI_BRIDGE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_GI_BRIDGE_HLSLI_

#include "./rt_path.hlsli"
#if defined(CONTROL_TEMPORAL_U58)
#error "CONTROL_TEMPORAL_*: they keep the rays' origins at u58 alone, which RTXDI's form does not read: a tree before R-2377"
#endif

// The passes run Basic, RTXPT's mode: the visibility functions of the ray-traced one are not asked for.
#define RTXDI_GI_ALLOWED_BIAS_CORRECTION RTXDI_BIAS_CORRECTION_BASIC
#include "Rtxdi/GI/ReSTIRGIParameters.h"
#include "Rtxdi/Utils/Math.hlsli"
#include "Rtxdi/Utils/RandomSamplerState.hlsli"

RWTexture2D<uint2> gi_surfaces[2] : register(u100);  // PackGiSurface's; two sets as surface_origins, this frame's at REUSE_SET
RWStructuredBuffer<RTXDI_PackedGIReservoir> gi_reservoirs : register(u102);
RWBuffer<float2> gi_offsets : register(u103);  // GI's own plain low-discrepancy offsets (DI's table is stratified)
#define RTXDI_GI_RESERVOIR_BUFFER gi_reservoirs
#define RTXDI_NEIGHBOR_OFFSETS_BUFFER gi_offsets
#include "Rtxdi/GI/Reservoir.hlsli"

// rt_d3d12.hpp GiPass: the library's parameter blocks as rtxdi::ReSTIRGIContext gives them.
cbuffer GiPass : register(b2) {
  RTXDI_GITemporalResamplingParameters gi_temporal;
  RTXDI_GISpatialResamplingParameters gi_spatial;  // samplingRadius in bounce texels
  uint gi_block_row_pitch;
  uint gi_array_pitch;
  float gi_boil_strength;  // 0: no boiling filter
  uint gi_roles;           // rt_reuse_bits.h GI_*; the neighbour offsets' mask from bit 16
};
#define GI_ARRAY(role) (((gi_roles & (role)) != 0u) ? 1u : 0u)

// [OURS: the bounce is kept without its albedo and denoised across neighbours, so a black or metal texel (its diffuse
// albedo 0) must still carry the light that arrives there: with a target of 0 its bounce was 0.]
static const float GI_ALBEDO_MIN = 0.01f;

struct RAB_Surface {
  float3 position;  // where its rays start: RTXPT's own receiver point [REF RtxdiApplicationBridge.hlsli:298-304]
  float depth;      // its view depth in its own frame; 0: no surface
  float3 normal;
  float roughness;
  float3 albedo;  // diffuse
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
  return surface.position;
}
RAB_Material RAB_GetMaterial(RAB_Surface surface) {
  return surface;
}

uint2 PackGiSurface(float3 normal, float3 albedo, float roughness) {
  const uint4 material = uint4(round(saturate(float4(albedo, roughness)) * 255.f));
  return uint2(OctahedralEncode(normal), material.r | (material.g << 8) | (material.b << 16) | (material.a << 24));
}

// `start`: surface_origins' (w 0: the sky).
RAB_Surface GiSurface(float4 start, uint2 packed, bool previous) {
  RAB_Surface surface = RAB_EmptySurface();
  if (start.w <= 0.f) return surface;
  surface.position = start.xyz;
  surface.depth = previous ? ClipOf(start.xyz, previous_view_projection).w : ClipOf(start.xyz, view_projection).w;
  surface.normal = OctahedralDecode(packed.x);
  surface.albedo = max(float3(packed.y & 0xFFu, (packed.y >> 8) & 0xFFu, (packed.y >> 16) & 0xFFu) / 255.f, GI_ALBEDO_MIN);
  surface.roughness = float(packed.y >> 24) / 255.f;
  return surface;
}

RAB_Surface RAB_GetGBufferSurface(int2 texel, bool previous) {
  if (any(texel < 0) || any(texel >= int2(bounce_width, bounce_height))) return RAB_EmptySurface();
  const uint set = previous ? 1u - REUSE_SET : REUSE_SET;
  return GiSurface(surface_origins[set][texel], gi_surfaces[set][texel], previous);
}

int2 RAB_ClampSamplePositionIntoView(int2 texel, bool previous) {
  return clamp(texel, 0, int2(bounce_width, bounce_height) - 1);
}

// RTXPT's thresholds [REF RtxdiApplicationBridge.hlsli:719-738]. Its plane hash and specular reflectivity: the paths have
// neither guide, and the reservoir's target is the diffuse lobe's alone.
bool RAB_AreMaterialsSimilar(RAB_Material a, RAB_Material b) {
  return RTXDI_CompareRelativeDifference(a.roughness, b.roughness, 0.5f)
         && abs(Luminance(a.albedo) - Luminance(b.albedo)) <= 0.25f;
}

// The light a surface's lobes send on from `direction`, its cosine in it: the diffuse one, Lambert's albedo / pi.
// [OURS: ATN Q1: the game applies the Light Bounce as diffuse light; the reflections trace the specular lobe.]
float3 GiLobe(RAB_Surface surface, float3 direction) {
  return surface.albedo * (saturate(dot(surface.normal, direction)) / RTXDI_PI);
}

// A sample of the sky, not of a surface: placed kMaxSceneDistance along its ray (rt_path.hlsli GI_SKY_DISTANCE).
bool GiSampleIsSky(float sample_distance) {
  return sample_distance > 0.5f * GI_SKY_DISTANCE;
}

// What a sample's light loses on its way to a receiver, as the paths' own: ContactShade at this receiver's distance, and a
// surface past the receiver's reach none, for its own rays bring the sky from there [OURS, existing: X02, ReuseTarget].
float GiShare(float sample_distance) {
  if (GiSampleIsSky(sample_distance)) return 1.f;
  return (sample_distance > FirstRange()) ? 0.f : ContactShade(sample_distance);
}

// [REF RtxdiApplicationBridge.hlsli:797-803: the luminance of the reflected light.]
float RAB_GetGISampleTargetPdfForSurface(float3 sample_position, float3 sample_radiance, RAB_Surface surface) {
  const float3 to_sample = sample_position - surface.position;
  const float sample_distance = length(to_sample);
  return max(0.f, Luminance(GiLobe(surface, to_sample / sample_distance) * sample_radiance)) * GiShare(sample_distance);
}

// [REF RtxdiApplicationBridge.hlsli:785-795.]
bool RAB_ValidateGISampleWithJacobian(inout float jacobian) {
  if (jacobian > 10.f || jacobian < 0.1f) return false;
  jacobian = clamp(jacobian, 1.f / 3.f, 3.f);
  return true;
}

// Where last frame showed a texel's surface: xy in texels, z the change of its view depth (RTXPT's motion vector). The
// camera's alone: the surfaces' own motion reaches the helper with the motion lane (ATN Q3), which changes this body only.
// Both cameras' jitter is in it, as in what each frame's texels hold. Behind last frame's camera: off its screen.
float3 GiMotion(RAB_Surface surface) {
  const float4 now = ClipOf(surface.position, view_projection);
  const float4 before = ClipOf(surface.position, previous_view_projection);
  if (before.w <= 0.f) return float3(-65536.f, -65536.f, 0.f);
  return float3((before.xy / before.w - now.xy / now.w) * float2(0.5f, -0.5f) * float2(width, height) / (float)bounce_scale, before.w - now.w);
}

RTXDI_ReservoirBufferParameters GiReservoirParameters() {
  RTXDI_ReservoirBufferParameters parameters = (RTXDI_ReservoirBufferParameters)0;
  parameters.reservoirBlockRowPitch = gi_block_row_pitch;
  parameters.reservoirArrayPitch = gi_array_pitch;
  return parameters;
}

RTXDI_RuntimeParameters GiRuntimeParameters() {
  RTXDI_RuntimeParameters parameters = (RTXDI_RuntimeParameters)0;
  parameters.neighborOffsetMask = gi_roles >> 16;
  parameters.frameIndex = frame;
  return parameters;
}

// One seed rule for every helper pass (rt_rtxdi_bridge.hlsli RabSampler's).
RTXDI_RandomSamplerState GiSampler(uint2 texel, uint dimension) {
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
  RTXDI_StoreGIReservoir(reservoir, GiReservoirParameters(), texel, GI_ARRAY(role));
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_GI_BRIDGE_HLSLI_
