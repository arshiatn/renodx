/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// DLAA (anti_aliasing.hpp, dlaa_bridge.hpp): the upscaler's inputs from the frame (t0) and the scene's depth (t1): the
// colour (u0), the depth (u1) and the motion (u2). The frame is the lit scene before the tone mapper (aa.hlsli
// AaSceneLight: its light as it is), or, where the game has no such path, the tone mapper's output (signed; Attila's t00
// writes it linear, rrbi_ G0): squared, sign kept; to 2.2 with aa.hlsli AaFrameGamma22; as it is with TW_AA_FRAME_LINEAR
// or AaFrameLinear; in BT.2020 so wide colours stay positive; beyond BT.2020: 0, signed with TW_DLAA_SIGNED_FEED. The motion
// in pixels to where each pixel was last frame (u2, x right, y down):
// objects' own where their depth is the final one (t3 / t4: written by the game's draws themselves, object_motion.hpp
// in-draw; else t2: drawn again, motion.hlsli MotionTexel), the rest the camera's, from the depth and both frames'
// cameras without the jitter (the game has no motion vectors of its own); 0 after a reset.
// MOTION_WITH_DEPTH (aa_dlaa_prepare_depth): u2's z too, last frame's view depth less this one's in world units [NV: NRD's 2.5D
// motion, README.md:890; NRD-Sample RaytracingShared.hlsli GetMotion `motion.z = viewZprev - viewZ`]; x and y as without.
#include "./aa.hlsli"
#include "./motion.hlsli"

// 0: the tone mapper's output read as 2.0 encoded (WH3...; Rome II's hdr_to_screen gamma 2.2; Thrones, and Attila with
// DLSS Input at Square Root, in SDR and for Ray Reconstruction after it, their t00 linear: rrbi_ G0; else aa.hlsli
// AaFrameLinear),
// 1 linear (Pharaoh / Troy: their ACES fits end without a root). Game copies define it first.
#ifndef TW_AA_FRAME_LINEAR
#define TW_AA_FRAME_LINEAR 0
#endif

// 1: a pixel of the sky's depth (1: the clear, and the dome's own, xyww around the camera) is a direction from the eye (w 0): only a
// turn moves it [NV: RTX Remix a437ee8 geometry_resolver.slangh:161-173, :448-450; vk_denoise_dlssrr primary.rgen:402-405;
// vk_gltf_renderer dlss_util.h:83-86; RTXDI FullSample GBufferHelpers.hlsli:61-79]. A game copy whose sky was not looked at defines 0 first.
#ifndef TW_AA_SKY_AT_INFINITY
#define TW_AA_SKY_AT_INFINITY 1
#endif

// R-942: 1 gives NVIDIA the colours beyond BT.2020 (a negative channel) signed: linear as they are, or the odd root
// sign(x) sqrt(|x|) that aa_dlaa_finish's sign-kept square (dlaa *= abs(dlaa)) undoes; 0 (default) clips them to 0.
// [OURS: the clip. NVIDIA names no form for negative channels: DLSS Programming Guide 310.9.16 3.1.2 (p9-10) bounds LDR
// input to 0..1 and gives HDR input no upper luminance bound, no word of a lower one.] Off: R-942's A/B (12-09,
// HARNESS_RR, synthetic BT.2020 patches, r942_rr.py): Ray Reconstruction does not carry the sign through (transfer
// 0.005); DLSS SR / DLAA not measured. Nothing defines it: an on build needs /D TW_DLAA_SIGNED_FEED=1.
#ifndef TW_DLAA_SIGNED_FEED
#define TW_DLAA_SIGNED_FEED 0
#endif

// The largest value the colour keeps, where the picture is a scene in the game's own format, which decodes past a half float
// (Rome Remastered's aa_scene_prepare). Undefined: no limit.
#ifdef TW_AA_LARGEST
#define TW_AA_LIMIT(colour) min(colour, TW_AA_LARGEST)
#else
#define TW_AA_LIMIT(colour) (colour)
#endif

Texture2D<float4> t_current : register(t0);
Texture2D<float> t_depth : register(t1);
Texture2D<uint2> t_object_motion : register(t2);  // motion.hlsli MotionTexel (unbound: none)
Texture2D<MOTION_DRAWN> t_drawn_motion : register(t3);  // the in-draw motion in render pixels
Texture2D<float> t_drawn_depth : register(t4);    // its depth (0: not written; unbound: none)
RWTexture2D<float4> t_rw_color : register(u0);
RWTexture2D<float> t_rw_depth : register(u1);
#ifdef MOTION_WITH_DEPTH
RWTexture2D<float4> t_rw_motion : register(u2);
#else
RWTexture2D<float2> t_rw_motion : register(u2);
#endif
// A traced frame's motion census (aa.hlsli g_taa_census; no counting else): the pixels whose motion the old code made non-finite
// or mirrored, by cause, the ones past FP16 (stored as its largest finite: a count alone, motion.hlsli), and the ones
// still non-finite at the guard (want 0).
RWByteAddressBuffer t_rw_motion_census : register(u3);

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  const int2 size = int2(g_aa_metrics.zw);
  if (any(int2(pixel) >= size)) return;
  const float4 current = t_current.Load(int3(pixel, 0));
  if (AaSceneLight()) {
    // Nothing over a half float's largest, an infinite channel with it, for every upscaler [NV: RTXPT 303b408
    // DenoisingLayers.hlsli:138 StoreStableRadiance].
    float3 light = min(max(current.rgb, 0.f), 65504.f);
    // Ray Reconstruction's picture, its colour before what is see-through too: a pixel whose brightest channel is over the limit is
    // scaled down to it, its colour kept [NV: DenoisingGuidesBaker.hlsl:497-499, the last step before the call;
    // IntroSample\PrepareGuideBuffers.hlsl:66-71].
    const float brightest = max(light.r, max(light.g, light.b));
    if (g_aa_reconstruction.x != 0.f && brightest > g_aa_reconstruction.x) light *= g_aa_reconstruction.x / brightest;
    t_rw_color[pixel] = float4(light, current.a);
  } else {
    // [OURS: the square root where g_dlaa_debug.w asks for it (upscaler_feed.hpp SquareRootFeed says when and why). It
    // departs from the guide's linear colour for HDR input (DLSS Programming Guide 310.9.16 3.1.2).]
    const float3 bt709 = ((TW_AA_FRAME_LINEAR || AaFrameLinear()) ? current.rgb
                                             : (AaFrameGamma22() ? AaDecodeFrame22(current.rgb) : (sign(current.rgb) * current.rgb * current.rgb)));
    const float3 bt2020 = mul(float3x3(0.6274040f, 0.3292820f, 0.0433136f,
                                       0.0690970f, 0.9195400f, 0.0113612f,
                                       0.0163916f, 0.0880132f, 0.8955950f), bt709);
#if TW_DLAA_SIGNED_FEED
    const float3 colour = isfinite(bt2020) ? bt2020 : 0.f;  // non-finite: 0 (the default's max() zeroes NaN)
    t_rw_color[pixel] = float4(g_dlaa_debug.w != 0.f ? sign(colour) * sqrt(abs(colour)) : colour, current.a);
#else
    const float3 colour = TW_AA_LIMIT(min(max(bt2020, 0.f), 65504.f));
    t_rw_color[pixel] = float4(g_dlaa_debug.w != 0.f ? sqrt(colour) : colour, current.a);
#endif
  }
  const float depth = t_depth.Load(int3(pixel, 0));
  t_rw_depth[pixel] = depth;

  const float2 uv = (float2(pixel) + 0.5f) * g_aa_metrics.xy;
  float4 world = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), depth, 1.f), g_taa_inverse_view_projection);
  // A point at infinity (w 0: an infinite far plane's depth) projects as a direction: not divided (the projections'
  // ratios below are the same either way).
  const bool census = g_taa_census.x != 0.f;
  [branch] if (census && world.w == 0.f) t_rw_motion_census.InterlockedAdd(0, 1u);
  if (world.w != 0.f) world /= world.w;
#if TW_AA_SKY_AT_INFINITY
  // Less the near plane's point: right also where the matrices are not from the eye. Not normalised: the lengths stay the world's.
  [branch] if (depth == 1.f && world.w != 0.f) {
    const float4 close = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.f, 1.f), g_taa_inverse_view_projection);
    world = float4(world.xyz - close.xyz / close.w, 0.f);
  }
#endif
  const float4 now = mul(world, g_taa_view_projection);
  const float4 before = mul(world, g_taa_previous_view_projection);
  // Behind or on last frame's camera plane (w <= 0 there): not seen last frame, so motion 0 as NVIDIA's (DLSS
  // Programming Guide 310.9.16 3.6.1.1, the camera's motion from the depth: `if (PrevClipPos.w > 0)`; Donut
  // motion_vectors_ps.hlsl), not a mirrored one (w < 0) or a non-finite one (w 0).
  [branch] if (census && before.w <= 0.f) t_rw_motion_census.InterlockedAdd(4, 1u);
  // precise: both sides rounded alike, so a still camera gives 0 (without it up to 3e-5 pixels on an RTX 5090, its sums fused;
  // tw_before_tonemap B17).
  precise float2 motion = 0.f;
  if (before.w > 0.f) motion = (before.xy / before.w - now.xy / now.w) * float2(0.5f, -0.5f) * g_aa_metrics.zw;
  [branch] if (census && any(abs(motion) > MOTION_LARGEST)) t_rw_motion_census.InterlockedAdd(8, 1u);
  if (g_dlaa_debug.x == 3.f) motion = 0.f;  // the Debug View's No Camera Motion: the objects' own alone
#ifdef MOTION_WITH_DEPTH
  // precise: 0 under a still camera, as x and y.
  precise float further = (g_dlaa_debug.x == 3.f) ? 0.f : (before.w - now.w);
#endif
  // An object's own where it is known; not known, the camera's: the one above, precise, not the draw's sums of it.
  MOTION_DRAWN object_motion;
  if (ObjectMotionAt(t_object_motion, t_drawn_motion, t_drawn_depth, int2(pixel), depth, object_motion) == MOTION_KNOWN) {
    [branch] if (census && !all(isfinite(object_motion))) t_rw_motion_census.InterlockedAdd(12, 1u);
    motion = object_motion.xy;
#ifdef MOTION_WITH_DEPTH
    further = object_motion.z;
#endif
  }
  [branch] if (census && !all(isfinite(motion))) t_rw_motion_census.InterlockedAdd(16, 1u);
#ifdef MOTION_WITH_DEPTH
  // The largest half float, as NRD-Sample's clamp: the share is R16G16B16A16_FLOAT with 16-bit motion.
  t_rw_motion[pixel] = (g_taa_reset == 0.f && all(isfinite(motion)))
                           ? float4(motion, isfinite(further) ? clamp(further, -MOTION_LARGEST, MOTION_LARGEST) : 0.f, 0.f)
                           : 0.f;
#else
  // u2 may be the share's R32G32B32A32_FLOAT (32-bit motion): the typed store fills its z and w with copies of x / y (fxc),
  // so they stay finite as x and y do; the helper's NRD reads z (times 0, nrd_d3d12.hpp).
  t_rw_motion[pixel] = (g_taa_reset == 0.f && all(isfinite(motion))) ? motion : 0.f;
#endif
}
