/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// DLAA (anti_aliasing.hpp): the upscaler's result (t0, as aa_dlaa_prepare gave it: the scene's light before the tone
// mapper, aa.hlsli AaSceneLight, taken as it is, nothing below 0; else BT.2020, or its square root for presets L and M and
// Ray Reconstruction) back to the frame's encoding (the tone mapper's signed BT.709: square root, sign kept; 1 / 2.2 with
// aa.hlsli AaFrameGamma22; as it is with TW_AA_FRAME_LINEAR or AaFrameLinear: Attila's t00 linear again), into the result
// (u0). The alpha: the frame's own (t1) at the input texel under the pixel (an upscaler gives colour alone: DLSS Programming
// Guide 310.9.16 3.16). Without a result (the view 5): the frame's corner of the input size stretched over the display.
// Its Debug View instead: the motion
// NVIDIA got (1: t2) or the objects' own (2: t3, motion.hlsli MotionTexel; t4 the depth), at the input size (top-left),
// stretched over the picture: the direction as the hue, brighter the faster (32 pixels a frame: full). Object Motion
// (t5 / t6 the in-draw motion and depth too): grey where an object's is the final surface but still (yellowish: drawn
// again, not in-draw), dark red where it is hidden (not used), the scene dimmed where there is none. Warp Error (4):
// last frame's input (t7, anti_aliasing.hpp's copy while this view is on) moved along the motion NVIDIA got, minus this
// frame's, orange the larger (a quarter of the encoded range: full); the jitter's sub-pixel steps show on edges.
#include "./aa.hlsli"
#include "./motion.hlsli"

// 0: the tone mapper's output read as 2.0 encoded (as aa_dlaa_prepare's),
// 1 linear (Pharaoh / Troy: their ACES fits end without a root). Game copies define it first.
#ifndef TW_AA_FRAME_LINEAR
#define TW_AA_FRAME_LINEAR 0
#endif

// 1: the result goes back into a scene whose format holds no negative values (Rome Remastered's aa_scene_finish).
#ifndef TW_AA_POSITIVE
#define TW_AA_POSITIVE 0
#endif

Texture2D<float4> t_dlaa : register(t0);
Texture2D<float4> t_current : register(t1);
Texture2D<float2> t_motion : register(t2);
Texture2D<uint2> t_object_motion : register(t3);
Texture2D<float> t_depth : register(t4);
Texture2D<float2> t_drawn_motion : register(t5);
Texture2D<float> t_drawn_depth : register(t6);
Texture2D<float4> t_warp_history : register(t7);
RWTexture2D<float4> t_rw_result : register(u0);
SamplerState s_linear_clamp : register(s0);

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  if (any(int2(pixel) >= int2(g_aa_metrics.zw))) return;
  const float2 input_position = (float2(pixel) + 0.5f) * g_dlaa_debug.yz * g_aa_metrics.xy;
  const int2 input = min(int2(input_position), int2(g_dlaa_debug.yz) - 1);
  const float4 current = t_current.Load(int3(input, 0));
  [branch] if (g_dlaa_debug.x == 5.f) {
    // [OURS: a frame without an upscaler's result, bilinear: no guide covers a missing answer, and the rest of the frame
    // draws at the display's size.] Read where the jitter moved the scene to, so the picture stands still.
    const float2 position = clamp(input_position + g_taa_jitter, 0.5f, g_dlaa_debug.yz - 0.5f) - 0.5f;
    const int2 low = int2(position);
    const int2 high = min(low + 1, int2(g_dlaa_debug.yz) - 1);
    const float2 share = position - float2(low);
    const float3 top = lerp(t_current.Load(int3(low, 0)).rgb, t_current.Load(int3(high.x, low.y, 0)).rgb, share.x);
    const float3 bottom = lerp(t_current.Load(int3(low.x, high.y, 0)).rgb, t_current.Load(int3(high, 0)).rgb, share.x);
    t_rw_result[pixel] = float4(max(lerp(top, bottom, share.y), 0.f), current.a);
    return;
  }
  if (g_dlaa_debug.x == 1.f || g_dlaa_debug.x == 2.f || g_dlaa_debug.x == 4.f) {
    const float3 now = current.rgb;
    const float3 scene = 0.1f * dot(abs(now), float3(0.2126f, 0.7152f, 0.0722f));
    if (g_dlaa_debug.x == 4.f) {
      // The motion points to where the pixel was; the same top-left place in the full-size copy.
      const float2 before_uv = (float2(input) + 0.5f + t_motion.Load(int3(input, 0))) * g_aa_metrics.xy;
      const float3 before = t_warp_history.SampleLevel(s_linear_clamp, before_uv, 0.f).rgb;
      const float error = dot(abs(before - now), float3(0.2126f, 0.7152f, 0.0722f));
      t_rw_result[pixel] = float4(max(float3(1.f, 0.5f, 0.f) * saturate(4.f * error), scene), current.a);
      return;
    }
    float3 colour = max(MotionColour(t_motion.Load(int3(input, 0))), scene);
    if (g_dlaa_debug.x == 2.f) {
      const float depth = t_depth.Load(int3(input, 0));
      const float drawn_depth = t_drawn_depth.Load(int3(input, 0));
      const uint2 object_motion = t_object_motion.Load(int3(input, 0));
      // -2 or less: drawn, without a motion of its own (dxbc.hpp STANDING_WORD).
      const bool moves = drawn_depth != 0.f && drawn_depth > -2.f;
      // Not known (the stored depth negative: the camera's motion) half as bright.
      colour = scene;
      if (moves && MotionDepthMatches(drawn_depth, depth)) {
        colour = max(MotionColour(t_drawn_motion.Load(int3(input, 0))), 0.2500449f) * (drawn_depth < 0.f ? 0.5f : 1.f);
      } else if (MotionTexelWritten(object_motion) && MotionDepthMatches(MotionTexelDepth(object_motion), depth)) {
        colour = max(MotionColour(MotionTexelMotion(object_motion)), float3(0.3f, 0.25f, 0.1f)) * (MotionTexelDepth(object_motion) < 0.f ? 0.5f : 1.f);
      } else if (moves || MotionTexelWritten(object_motion)) {
        colour = float3(0.40000334f, 0.f, 0.f);
      }
    }
    t_rw_result[pixel] = float4(colour, current.a);
    return;
  }
  float3 dlaa = t_dlaa.Load(int3(pixel, 0)).rgb;
  if (AaSceneLight()) {
    t_rw_result[pixel] = float4(max(dlaa, 0.f), current.a);
    return;
  }
  // [OURS: the square of aa_dlaa_prepare's root (upscaler_feed.hpp SquareRootFeed), sign kept.]
  if (g_dlaa_debug.w != 0.f) dlaa *= abs(dlaa);
#if TW_AA_POSITIVE
  const float3 linear_color = max(mul(float3x3(1.6604910f, -0.5876411f, -0.0728499f,
                                               -0.1245505f, 1.1328999f, -0.0083494f,
                                               -0.0181508f, -0.1005789f, 1.1187297f),
                                      dlaa), 0.f);
#else
  const float3 linear_color = mul(float3x3(1.6604910f, -0.5876411f, -0.0728499f,
                                           -0.1245505f, 1.1328999f, -0.0083494f,
                                           -0.0181508f, -0.1005789f, 1.1187297f),
                                  dlaa);
#endif
  t_rw_result[pixel] = float4(((TW_AA_FRAME_LINEAR || AaFrameLinear()) ? linear_color
                                                  : (AaFrameGamma22() ? AaEncodeFrame22(linear_color) : (sign(linear_color) * sqrt(abs(linear_color))))),
                              current.a);
}
