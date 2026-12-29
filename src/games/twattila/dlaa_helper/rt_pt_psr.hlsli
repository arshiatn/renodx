/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What a mirror shows, for Ray Reconstruction (NVIDIA's primary surface replacement, all three of its switches on as shipped): where a
// path's first draws are a mirror's, the first surface seen in it that is none, with its normal, roughness and colours and the motion of
// its picture. The depth stays the mirror's. rr_psr.hlsl hands it over; rt_rtxdi_pt_bridge.hlsli records it (RAB_PathTrace) and keeps it
// (PtStorePsr). Written new from RTXDI FullSample's.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/PSRUtils.hlsli:104-350; Source/RenderPasses/LightingPasses/
// LightingPasses.h:92-94; Source/App/SceneRenderer.cpp:1645-1668.
// The direction and the length of the light that arrives at the seen surface are NRD's alone (PT_PSR_LIGHT, rt_nrd_front.hlsl); Ray Reconstruction takes
// the whole colour. That build keeps the F0 where the other has the specular albedo, as FullSample's u_PSRSpecularF0.
// Other than there: the order of the mirrors' matrices is RTXPT's (spec:rtxpt@303b408:Rtxpt/Shaders/PathTracer/
// PathTracerDenoisingLayersHandleHit.hlsli:63-82, :288, :296), for FullSample's is wrong from the second mirror on; the record is emptied
// before each walk that makes one, for one user data serves up to four neighbours here
// (spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/SpatialResampling.hlsli:182-226).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_PSR_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_PSR_HLSLI_

#if defined(PT_NRD) && !defined(PT_MATTE)
#define PT_PSR_LIGHT  // the build for NRD that has the shine
#endif

// The record of each pixel, at the render size. No clearing: only the frame's own stamp in motion.w is one [OURS OP-440: storage;
// FullSample clears its planes each frame, SceneRenderer.cpp:1450-1461].
RWTexture2D<float4> pt_psr_motion : register(u148);    // xy pixels to last frame's place, z the change of view depth, w PT_PSR_STAMP
RWTexture2D<float4> pt_psr_normal : register(u149);    // the normal as the mirrors show it, the roughness
RWTexture2D<uint> pt_psr_albedo : register(u150);      // the matte colour as a first surface's guide has it, linear, 11, 11 and 10 bits
RWTexture2D<uint> pt_psr_specular : register(u151);    // the specular albedo, the same (PT_PSR_LIGHT: the F0)
#if defined(PT_PSR_LIGHT)
RWTexture2D<uint> pt_psr_light : register(u196);       // the way to the light from the seen surface, as the mirrors show it (PtPsrLight; 0: none)
#endif
#if defined(RT_HIT_MATERIALS)
// What stands for the pixel in the reuse (PtPictureOf): the first surface behind its mirrors that is no lone mirror itself, its normal as
// they show it and the way there from the pixel's surface (metres), 0 where none is met. The initial pass writes it at every pixel, and no
// draw changes it, while the record above goes on or ends by one: polished stone's shine is a mirror's draw too.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/GenerateInitialSamples.hlsl:83-89 (a plane of its own beside the
// record, u_NeighborSelectionGBuffer; its view depth is made by the reader, who has the pixel's ray); where it ends: spec:rtxpt@303b408:
// Rtxpt/Shaders/PathTracer/PathTracerDenoisingLayersHandleHit.hlsli:119, :186, :273.
RWTexture2D<float4> pt_psr_picture : register(u183);
#else
RWTexture2D<float> pt_psr_depth : register(u183);      // Matched ReSTIR Neighbours alone (else null): the picture's view depth
#endif
// Minus the stamp: the water's (rt_pt_water.hlsl), whose planes hold the share of the mirrored light in motion.x, 1 + the roughness
// of a river's waves in motion.z (0: near water), the water's own specular albedo in the normal's place, and what it mirrors in the others.
#define PT_PSR_STAMP float((g_Const.runtime.frameIndex & 0x7FFFFFu) + 1u)

struct PtPsr {
  float length;          // from the pixel's surface to the recorded one, the whole way (metres)
  float3x3 mirror;       // v as the mirrors show it: mul(mirror, v)
  float3 normal;
#if defined(PT_BODY_POINTS) && PT_BODY_POINTS == 3
  float3 moved;          // last frame's place of what they show less today's, as they show it (metres)
#endif
  float roughness;
  uint albedo;
  uint specular_albedo;
#if defined(PT_PSR_LIGHT)
  // [NV: PSRUtils.hlsli hitT, packedL, mainPathHitT, mainPathPackedL]
  float light_distance;  // from the recorded surface to its light or its next hit, metres (0: no ray left it)
  uint light;            // the way there (PtPsrLight; 0: none)
  float main_distance;   // the path's own first ray that is no mirror's: 0 not drawn yet, -1 drawn, then its length
  uint main_light;       // its direction
#endif
  bool enabled;          // this walk records
  bool active;           // every draw so far was a mirror's
  bool recorded;
#if defined(PT_PICTURE_KEPT)
  float3 sky;            // the sky's light that a path of lone mirrors alone brings the pixel (PtStoreMirroredSky); 0: none
#endif
};

// Light without noise for the matte colour's guide, below 1 by its brightest channel (ReinhardMax) and its root taken, in the albedo plane's bits.
// src: spec:rtxpt@303b408:Rtxpt/ProcessingPasses/DenoisingGuidesBaker.hlsl:354-357; Shaders/PathTracer/Utils/Utils.hlsli:97-102.
uint PtPackSteadyLight(float3 light) {
  const uint3 colour = uint3(sqrt(light / (max(light.r, max(light.g, light.b)) + 1.f)) * float3(2047.f, 2047.f, 1023.f) + 0.5f);
  return colour.r | (colour.g << 11) | (colour.b << 22);
}

// A solid mirror that shows the sky, itself or by other such mirrors: 2 in the motion's y, minus the stamp as the water's. Its light has no noise, so
// rr_psr.hlsl lays it into the matte colour [NV: RTXPT 303b408 PathTracer.hlsli:141-142, DenoisingLayers.hlsli:137-141 StoreStableRadiance]. A
// surface that has a matte lobe beside its mirror has no such record [OURS OP-692: which of the two a frame draws would flicker in the guide;
// RTXPT follows its mirrors apart from the draws].
static const float PT_PSR_SOLID_SKY = 2.f;

// Whether the pixel has a record of this frame.
bool PtPsrStands(uint2 pixel) { return PT_PSR_ON && pt_psr_motion[pixel].w == PT_PSR_STAMP; }

#if defined(PT_PSR_LIGHT)
// `direction` as the mirrors show it, packed; never 0, which says that there is none.
uint PtPsrLight(PtPsr psr, float3 direction) { return max(OctahedralEncode(mul(psr.mirror, direction)), 1u); }
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_PSR_HLSLI_
