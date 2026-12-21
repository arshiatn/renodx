/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA Image Scaling's NVSharpen (NIS SDK v1.0.3, MIT, its file unmodified) on the tone mapper's linear output after DLSS
// (nis_sharpen.hpp; DLSS Sharpness) [NV: NIS_Scaler.h "must occur during the post-processing phase after tone-mapping";
// RTX UI guide: NIS the preferred sharpener beside DLSS, on a slider]. NIS_HDR_MODE_LINEAR: linear BT.709, 1.0 = 80 nits; the
// frame's 1.0 is `g_white` of those: taken in and out by the two wrappers below, so that NVIDIA's constants hold.
// nis_sharpen_sdr.cs_5_0.hlsl: NIS_HDR_MODE_NONE, SDR's encoded colour as it is (`g_white` 1).
#define NIS_HLSL 1
#define NIS_SCALER 0
#ifndef NIS_HDR_MODE
#define NIS_HDR_MODE 1
#endif
// NIS_Config.h NISOptimizer for NVIDIA's GPUs without half precision.
#define NIS_BLOCK_WIDTH 32
#define NIS_BLOCK_HEIGHT 32
#define NIS_THREAD_GROUP_SIZE 128

// NIS_Main.hlsl's layout (NISConfig), `reserved0` ours.
cbuffer nis_settings : register(b0) {
  float kDetectRatio;
  float kDetectThres;
  float kMinContrastRatio;
  float kRatioNorm;
  float kContrastBoost;
  float kEps;
  float kSharpStartY;
  float kSharpScaleY;
  float kSharpStrengthMin;
  float kSharpStrengthScale;
  float kSharpLimitMin;
  float kSharpLimitScale;
  float kScaleX;
  float kScaleY;
  float kDstNormX;
  float kDstNormY;
  float kSrcNormX;
  float kSrcNormY;
  uint kInputViewportOriginX;
  uint kInputViewportOriginY;
  uint kInputViewportWidth;
  uint kInputViewportHeight;
  uint kOutputViewportOriginX;
  uint kOutputViewportOriginY;
  uint kOutputViewportWidth;
  uint kOutputViewportHeight;
  float g_white;
  float g_unused;
};

SamplerState samplerLinearClamp;  // named by NVSharpen, unread (Frame)
Texture2D<float4> frame : register(t0);
RWTexture2D<float4> sharpened : register(u0);

// What NVSharpen samples: the frame in units of 80 nits. It samples texel centres alone, loaded here as they are. [OURS:
// NVSharpen takes the root of the luminance, and one pixel that is not a number, infinite or below black would spread
// over its 5 x 5 neighbours: such a pixel is black.]
struct Frame {
  float4 SampleLevel(SamplerState unused, float2 uv, int mip) {
    const int2 size = int2(kInputViewportWidth, kInputViewportHeight);
    float4 colour = frame.Load(int3(clamp(int2(floor(uv * float2(size))), 0, size - 1), mip));
    colour.rgb *= g_white;
    const float luminance = dot(colour.rgb, float3(0.2126f, 0.7152f, 0.0722f));
    if (!(luminance >= 0.f && luminance <= 65504.f * g_white) || !all(abs(colour.rgb) <= 65504.f * g_white)) colour.rgb = 0.f;
    return colour;
  }
};
static Frame in_texture;
// Where NVSharpen stores its texel `op` (NVTEX_STORE: out_texture[position] = op): back in the frame's units first.
#define out_texture op.rgb /= g_white; sharpened

#include "../../../external/Streamline/source/plugins/sl.nis/NIS/NIS_Scaler.h"

[numthreads(NIS_THREAD_GROUP_SIZE, 1, 1)]
void main(uint3 block : SV_GroupID, uint3 thread_id : SV_GroupThreadID) {
  NVSharpen(block.xy, thread_id.x);
}
