/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What the passes of the unified mode's ReSTIR PT module share (R-1865 step P-0, b_u3d_1215 section 13): its constants (b6),
// its buffers and textures under the names NVIDIA's RTXDI-Library 3.2 reads them by, the pixel's motion, the G-buffer's
// material and its last frame's copy, and the bridge functions that need no path tracer. rt_rtxdi_pt_bridge.hlsli includes
// it; the duplication map's passes include it alone. The library's headers come from the unmodified copy in build\downloads
// (NVIDIA RTX SDKs License; build.ps1's -I; -enable-16bit-types). This software contains source code provided by NVIDIA
// Corporation.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_COMMON_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_COMMON_HLSLI_

#include "./rt_pt_constants.h"
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"

// NVIDIA's sample's name: the library's neighbour choice reads its count through it (rt_pt_constants.h PtConstants).
ConstantBuffer<PtConstants> g_Const : register(b6);

// The G-buffer's specular F0 (dlaa_bridge.h Shared::specular_f0): rgb gamma 2.2, a 1 where water was drawn over it, 0 on the sky.
Texture2D<unorm float4> specular_f0 : register(t35);
// xy: pixels to where each pixel was last frame, without the jitter (PT_GAME_MOTION); z: last frame's view depth less this one's (PT_GAME_DEPTH).
Texture2D<float4> render_motion : register(t16);
Buffer<float2> pt_neighbour_offsets : register(t27);  // ReSTIR PT's own, rt_pt_host.hpp PT_NEIGHBOUR_OFFSETS
// Slices of the library's reservoirs: the reuse passes' two slots and, where the frame keeps them, the preserved initial samples
// (spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/ReSTIRPT.h:22-24).
RWStructuredBuffer<RTXDI_PackedPTReservoir> pt_reservoirs : register(u104);
RWTexture2D<uint> pt_sample_ids : register(u105);
RWTexture2D<unorm float2> pt_dup_map : register(u106);  // x copies of the pixel's sample around it, y its age
RWTexture2D<float> pt_smoothed[2] : register(u107);     // this frame's PT_SMOOTHED_SET, the other the last frame's
// The last frame's G-buffer beside previous_positions (rt_camera.hlsli): the final pass writes it after the temporal pass has
// read it. NVIDIA's sample keeps two G-buffers and swaps them (RtxdiApplicationBridge\RAB_Buffers.hlsli:22-31).
RWTexture2D<uint> pt_previous_normals : register(u109);         // OctahedralEncode
RWTexture2D<uint> pt_previous_base_colour : register(u110);     // PtPackMaterial.x
RWTexture2D<uint> pt_previous_specular_rough : register(u111);  // PtPackMaterial.y

#define RTXDI_NEIGHBOR_OFFSETS_BUFFER pt_neighbour_offsets
#define RTXDI_PT_RESERVOIR_BUFFER pt_reservoirs
#define RTXDI_PT_SAMPLE_ID_TEXTURE pt_sample_ids
#define RTXDI_PT_DUPLICATION_MAP pt_dup_map
#define RTXDI_PT_SMOOTHED_DUPLICATION_MAP pt_smoothed[(g_Const.flags & PT_SMOOTHED_SET) != 0u ? 1u : 0u]
#define RTXDI_PT_PREV_SMOOTHED_DUPLICATION_MAP pt_smoothed[(g_Const.flags & PT_SMOOTHED_SET) != 0u ? 0u : 1u]
#if defined(PT_MATCHED)
// Matched ReSTIR Neighbours' builds (the choice's pass and its spatial pass): four neighbours a pixel, packed.
RWByteAddressBuffer pt_selection : register(u112);
#define RTXDI_SPATIAL_NEIGHBOR_SELECTION_BUFFER pt_selection
#endif

#include "Rtxdi/Utils/Math.hlsli"

// The path tracer's values of the constants, each a macro so that the lab's kernels, which no pass of the module
// feeds (rt_pt_bridge_lab.hlsl), give theirs.
#if !defined(PT_REACH)
#define PT_REACH g_Const.reach
#define PT_EYE g_Const.eye.xyz
#define PT_MINIMUM_THROUGHPUT g_Const.minimum_throughput
#define PT_ROULETTE_CONTINUE g_Const.roulette_continue
#define PT_FIRST_SKY ((g_Const.flags & PT_SKY_FIRST) != 0u)
// The first surface's matte sky is Path-Traced Ambient's, whoever brings it: grass near the start stops the shine's too then.
#define PT_AMBIENT_SKY ((g_Const.flags & (PT_SKY_FIRST | PT_SKY_DIRECT)) != 0u)
#if defined(MUTANT_SKY_UNREAD)
#define PT_SKY_READ false  // tests only
#else
#define PT_SKY_READ ((g_Const.flags & PT_SKY_UNREAD) == 0u)
#endif
#if defined(PT_MATTE)
// The kernels of the frames without PT_LOBES: none of the shine's code, whose room every pixel would pay for (5.6 ms at 4K).
// src: spec:rtxpt@303b408:Rtxpt/AdvancedSample.cpp:54, Rtxpt/Materials/MaterialsBaker.cpp:1315 (a feature is a build of its own).
#define PT_SHINE_ON false
#else
#define PT_SHINE_ON ((g_Const.flags & PT_LOBES) != 0u)
#define PT_PSR_ON   ((g_Const.flags & PT_PSR) != 0u)
#endif
#define PT_GUIDE_F0(pixel) specular_f0[pixel].rgb
#define PT_MIRROR_BOUNCES g_Const.extra_mirror_bounces
#define PT_TORCH_TRIES g_Const.torch_tries
#endif
// No mirror without the shine's code, and no planes in the lab's kernels.
#if !defined(PT_PSR_ON)
#define PT_PSR_ON false
#endif
// The frame's direct light brings the shine's sky too: not before the light memory holds both lobes. It has the matte one's (PT_SKY_DIRECT). While it does
// not, all light that waits in `reflection` for the last pass came down the path's own first way, and the smoke there dims it (rt_pt_initial.hlsl).
#define PT_DIRECT_SKY false
// F0 is linear in the maths, gamma 2.2 in the guide and in last frame's copy of it.
#if defined(MUTANT_F0_NO_GAMMA)
#define PtLinearF0(coded) (coded)  // tests only
#else
#define PtLinearF0(coded) pow(coded, 2.2f)
#endif

// The three eyes the library's footprint rule takes, into a pass's runtime parameters.
// src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/PathReconnectibility.hlsli:29-38;
// spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/TemporalResampling.hlsl:59-61.
#if defined(MUTANT_PREV_EYE_NOW)
#define PT_PREVIOUS_EYE        g_Const.eye.xyz
#define PT_SECOND_PREVIOUS_EYE g_Const.eye.xyz
#elif defined(CONTROL_PREV_EYE_MOVED)
// Tests only: NVIDIA's sample gives its last two eyes and the library moves the last one on by the camera's last step
// (PathReconnectibility.hlsli:34), on an even pan this frame's eye: paths that have just become joinable then lose light.
#define PT_PREVIOUS_EYE        g_Const.previous_eye.xyz
#define PT_SECOND_PREVIOUS_EYE g_Const.second_previous_eye.xyz
#else
// Last frame's own eye, given twice so that the library adds no step: the threshold's x0 is the path's own camera point
// (Lin et al. 2026, ReSTIR PT Enhanced, eq. 5).
#define PT_PREVIOUS_EYE        g_Const.previous_eye.xyz
#define PT_SECOND_PREVIOUS_EYE g_Const.previous_eye.xyz
#endif
#define PT_SET_EYES(parameters)               \
  parameters.cameraPos = g_Const.eye.xyz;     \
  parameters.prevCameraPos = PT_PREVIOUS_EYE; \
  parameters.prevPrevCameraPos = PT_SECOND_PREVIOUS_EYE;

// The motion of the point at `position`, `last_position` last frame, `view_depth` from this camera and `last_depth` from the last frame's (over 0):
// both cameras look at the point itself, each without its jitter. Not from the pixel: the picture's jitter may lie beside the rows
// (rt_camera.hlsli jitter_words), and the difference would keep it.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/PSRUtils.hlsli:193-206 GetPSRMotionVector.
float3 PtPointMotion(float3 position, float3 last_position, float last_depth, float view_depth) {
  float2 moved = UnshearedScreen(last_position, previous_view_projection) - UnshearedScreen(position, view_projection);
#if defined(MUTANT_MOTION_JITTER_KEPT)
  moved -= PictureShift(view_depth) * float2(width, height);  // tests only: from the pixel, as before
#endif
  return float3(moved, last_depth - view_depth);
}

// The motion of the surface at `position` (metres, view depth `view_depth`) on `pixel`: from this pixel to the last
// frame's in pixels, without either frame's jitter, and its view depth's change (0 behind the last camera: the temporal
// pass's fallback looks there).
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/GBufferHelpers.hlsli:33-58 GetMotionVector.
// The game's motion is the thing's own, its change of depth too. On a frame without it (no DLSS and no TAA, or the frame after a
// camera cut) it is the camera's alone; so is the change of depth from an add-on or a recording whose motion has two channels.
float3 PtMotion(uint2 pixel, float3 position, float view_depth) {
#if defined(MUTANT_MOTION_0)
  return 0.f;
#endif
  const float3 shared_motion = render_motion[pixel].xyz;
  const float last_depth = ((g_Const.flags & PT_GAME_DEPTH) != 0u) ? (view_depth + shared_motion.z) : ClipOf(position, previous_view_projection).w;
  if (!(last_depth > 0.f)) return 0.f;
  if ((g_Const.flags & PT_GAME_MOTION) != 0u) return float3(shared_motion.xy, last_depth - view_depth);
  return PtPointMotion(position, position, last_depth, view_depth);
}

// A surface's material as NVIDIA's sample's G-buffer has it (RtxdiApplicationBridge\RAB_Material.hlsli:26-33).
// Its F0 is linear; 0 where the frame has none (PT_LOBES).
struct RAB_Material {
  float3 diffuse_albedo;
  float3 specular_f0;
  float roughness;
};

// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_Material.hlsli:112-128, its
// luminance spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/HelperFunctions.hlsli:34-37.
bool RAB_AreMaterialsSimilar(RAB_Material a, RAB_Material b) {
#if defined(MUTANT_MATERIALS_SIMILAR)
  return true;
#endif
  const float3 luminance = float3(0.299f, 0.587f, 0.114f);
  return RTXDI_CompareRelativeDifference(a.roughness, b.roughness, 0.5f)
         && abs(dot(a.specular_f0, luminance) - dot(b.specular_f0, luminance)) <= 0.25f
         && abs(dot(a.diffuse_albedo, luminance) - dot(b.diffuse_albedo, luminance)) <= 0.25f;
}

// A material in two words, eight bits a field: the roughness guide's own precision, and RAB_GetGBufferSurface rounds this
// frame's base colour to them, so this frame's fields and the last frame's copy of them are the same numbers.
uint2 PtPackMaterial(RAB_Material material) {
  const uint3 albedo = uint3(saturate(material.diffuse_albedo) * 255.f + 0.5f);
  const uint4 specular = uint4(float4(pow(saturate(material.specular_f0), 1.f / 2.2f), saturate(material.roughness)) * 255.f + 0.5f);
  return uint2(albedo.r | (albedo.g << 8) | (albedo.b << 16), specular.r | (specular.g << 8) | (specular.b << 16) | (specular.a << 24));
}

RAB_Material PtUnpackMaterial(uint2 packed) {
  RAB_Material material;
  material.diffuse_albedo = float3((packed.xxx >> uint3(0u, 8u, 16u)) & 0xFFu) / 255.f;
  material.specular_f0 = PtLinearF0(float3((packed.yyy >> uint3(0u, 8u, 16u)) & 0xFFu) / 255.f);
  material.roughness = float(packed.y >> 24) / 255.f;
  return material;
}

// PtPackMaterial.x's spare bits: the pixel lay on a plane (rt_scene.hlsli PlanarOf), so its rays left along the normal.
static const uint PT_PLANAR = 1u << 24;
// And that it shone on a plant or cloth (PtStrand).
static const uint PT_STRAND = 1u << 25;
// And that light goes through the cloth or sail it lay on (rt_path.hlsli SeenSheet), shiny or not.
static const uint PT_SHEET = 1u << 26;

// The primary surface's base colour in the path's throughput, the target and the final demodulation. NVIDIA's sample takes
// the G-buffer's unchanged (RtxdiApplicationBridge\RAB_Material.hlsli:79).
// [OURS OP-007: the number and both ends of it are RTXPT's, not that a path's throughput carries it]: at least 0.04 a channel, and none (no lobe, no light) where the G-buffer's is 0 in every channel. It cancels for
// every denoiser: the last pass divides by the same value and the Light Bounce apply multiplies with the real colour, also over
// neighbours. What it does: NVIDIA's minimum throughput (rt_rtxdi_pt_bridge.hlsli) would end every path at a dark surface. The
// number is RTXPT's for NRD alone (spec:rtxpt@303b408:Rtxpt/ProcessingPasses/PostProcess.hlsl:20-25); its Ray Reconstruction
// guides have rr_specular.hlsli RrDiffuseAlbedo's.
// MUTANT_NO_ALBEDO_FLOOR: without it (test\tw_rt_pt, part dark).
float3 PtBaseColour(float3 diffuse_albedo) {
#if defined(MUTANT_ZERO_ALBEDO_FLOOR)
  if (all(diffuse_albedo == 0.f)) return 1.0e-4f;
#elif defined(MUTANT_NO_ALBEDO_FLOOR)
  return diffuse_albedo;
#endif
  return any(diffuse_albedo > 0.f) ? max(diffuse_albedo, 0.04f) : 0.f;
}

// The light a pixel shows (its sample's weight x target function) without its base colour: the diffuse half of NVIDIA's
// split (rt_pt_final.hlsl), with its guard against what is no light. 0 without a base colour.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/FinalShading.hlsl:43-50, :71-80.
float3 PtDemodulate(float3 reflected, float3 base_colour) {
#if defined(MUTANT_NO_DEMODULATE)
  base_colour = 1.f;
#endif
  const float3 light = reflected / base_colour;
  return select(and(isfinite(light), light >= 0.f), light, 0.f);
}

// A neighbour past the screen's edge is the one mirrored at that edge.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_SpatialHelpers.hlsli:20-35.
int2 RAB_ClampSamplePositionIntoView(int2 pixel, bool previous) {
  const int2 size = int2(bounce_width, bounce_height);
  pixel = select(pixel < 0, -pixel, pixel);
  return select(pixel >= size, 2 * size - pixel - 1, pixel);
}

// How many pixels around the last frame's hold its sample (the history cut by duplicates).
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_Buffers.hlsli:142-148.
uint RAB_GetDuplicationMapCount(int2 previous_pixel) {
#if defined(MUTANT_DUP_COUNT_0)
  return 0u;
#endif
  if (any(previous_pixel < 0) || any(previous_pixel >= int2(bounce_width, bounce_height))) return 0u;
  return uint(round(saturate(pt_dup_map[uint2(previous_pixel)].x) * 255.f));
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_COMMON_HLSLI_
