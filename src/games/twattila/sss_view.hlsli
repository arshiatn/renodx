/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_SSS_VIEW_HLSLI_
#define SRC_GAMES_TWATTILA_SSS_VIEW_HLSLI_

// Screen-space shadows' view positions and normals from the depth (sss_upsample, Attila's sss_soft). The includer declares
// t_sss_depth (sss_depth's) and the camera's inv_projection (camera_VS_PS c17, Attila's layout) first.
#include "./sss.hlsli"

// A render pixel's view position (sss_bend.cs_5_0.hlsl's) at `depth`.
float3 ViewPositionOf(int2 pixel, float depth)
{
  const float2 uv = (float2(pixel) + 0.5f) / g_sss_render_size;
  const float4 view = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), depth, 1.f), inv_projection);
  return view.xyz / view.w;
}

// At its own depth (foliage's marked negative).
float3 ViewPosition(int2 pixel)
{
  return ViewPositionOf(pixel, abs(t_sss_depth[pixel]));
}

// Its surface's normal from the depth, facing the camera (depth_normal.hlsli, as the ambient occlusion and the Light Bounce).
#define DEPTH_NORMAL_DEPTH(texel) abs(t_sss_depth[texel])
#define DEPTH_NORMAL_POSITION(texel, depth) ViewPositionOf(texel, depth)
#define DEPTH_NORMAL_SIZE int2(g_sss_render_size)
#define DEPTH_NORMAL_SKY 1.f
#include "./depth_normal.hlsli"

float3 ViewNormal(int2 pixel, float3 position)
{
  return NvidiaPlaneNormal(pixel, abs(t_sss_depth[pixel]), position);
}

#endif  // SRC_GAMES_TWATTILA_SSS_VIEW_HLSLI_
