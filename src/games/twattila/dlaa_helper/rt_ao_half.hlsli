/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// RT AO at Half Resolution (NVIDIA) (R-1994, d_r1994_rtao_1217.md 4.2-4.5; dlaa_bridge.h RT_SCENE_AO_HALF): RTXPT 1.9.0's
// RT AO (IntroSample step 1), written here from its method [NV: Rtxpt/Shaders/IntroSample/RTAOTrace.hlsl,
// AOSpatialPass.hlsl, AOTemporalUpscale.hlsl, IntroSampleCommon.hlsli; IntroSample/AORenderer.cpp]: one trace per half
// texel at the full pixel it stands for (rt_ao_half.hlsl), a 4 x 4 depth-bilateral filter at half resolution, then one
// pass over the trace's pixels that upscales bilaterally, reprojects a half-resolution history and writes `ambient`
// (rt_ao_filter.hlsl AO_SPATIAL, AO_TEMPORAL). On the trace request's bindings (rt_d3d12.hpp), after rt_trace's sun part.
// Port notes (4.3): RTXPT's device-depth tests in view z (|z_s - z_c| < 0.05 z_s is its |d_s - d_c| < 0.05 d_c for
// d = n / z); view z is clip.w through this frame's registers (row 3: no jitter), as NRD's front takes it
// (rt_nrd_front.hlsl), not positions' w (the camera's distance); half-resolution R32F view z at the pixels the texels stand
// for, which is what RTXPT reads there; the camera's motion through the registers without the jitter's shear (C').
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_AO_HALF_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_AO_HALF_HLSLI_

#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"

// b2 (rt_d3d12.hpp Trace's ao_constants): the chain's own last camera (its state, not the trace's history's), the half grid,
// the form's bits.
cbuffer AoHalf : register(b2) {
  float4 ao_previous_view_projection[4];  // when the chain last ran, for places from this frame's eye
  uint half_width;
  uint half_height;
  uint ao_form;  // AO_*
  uint ao_padding;
};
static const uint AO_HISTORY_VALID = 1u;  // the chain ran the frame before at this size, both cameras rigid (4.5) [OURS-10]
static const uint AO_PARITY = 2u;         // this run writes set 1 of the history and view z, reads set 0; else the other way
static const uint AO_GUIDES = 4u;         // guide_normals holds this frame's G-buffer normals
static const uint AO_MOTION = 8u;         // render_motion holds this frame's motion (dlaa_bridge.h RT_SCENE_TRACE_MOTION)
static const uint AO_MOTION_DEPTH = 32u;  // and its z the change of the view depth (dlaa_bridge.h RT_SCENE_MOTION_DEPTH)
static const uint AO_TRUTH = 16u;         // RENODX_TW_TEST_AO_FORM=truth: every pixel traced, its mean into `ambient`

RWTexture2D<unorm float> ambient : register(u1);
RWTexture2D<unorm float> ao_raw : register(u90);
RWTexture2D<unorm float> ao_filtered : register(u91);
RWTexture2D<unorm float> ao_history[2] : register(u92);
RWTexture2D<float> ao_view_z[2] : register(u94);  // 0: sky
Texture2D<float4> guide_normals : register(t12);  // world normals (x 0: none), as rt_path.hlsli's
Texture2D<float4> render_motion : register(t16);  // xy pixels to where each pixel was last frame, without the jitter; z its last view depth less this one

// The set this run writes (the other: the last run's).
uint AoNow() {
  return ((ao_form & AO_PARITY) != 0u) ? 1u : 0u;
}

// The trace pixel a half texel stands for: 2h plus (h.y & 1, h.x & 1), within the trace [NV: IntroSampleCommon.hlsli
// :124-134 HalfResSubPixelOffset, HalfToFullRes].
uint2 HalfToFull(uint2 texel) {
  return min(texel * 2u + uint2(texel.y & 1u, texel.x & 1u), uint2(width, height) - 1u);
}

// View z at a world position through this frame's registers (clip.w).
float ViewZ(float3 world) {
  return ClipOf(world, view_projection).w;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_AO_HALF_HLSLI_
