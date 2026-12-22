/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_SSS_VIEW_HLSLI_
#define SRC_GAMES_TWATTILA_SSS_VIEW_HLSLI_

// Screen-space shadows' view positions and normals from the depth (sss_upsample, Attila's sss_soft). The includer declares
// t_sss_depth (sss_depth's) and the camera's inv_projection (camera_VS_PS c17, Attila's layout) first.
#include "./sss.hlsli"

// A render pixel's view position (sss_bend.cs_5_0.hlsl's), from its depth (foliage's marked negative).
float3 ViewPosition(int2 pixel)
{
  const float2 uv = (float2(pixel) + 0.5f) / g_sss_render_size;
  const float4 view = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), abs(t_sss_depth[pixel]), 1.f), inv_projection);
  return view.xyz / view.w;
}

// Its surface's normal from the depth, facing the camera: across and down, the step to the neighbour nearer in depth (not
// over an edge; adapted from NVIDIA's MinDiff [REF: NVIDIA HBAO+, src/shaders/src/ReconstructNormal_Common.hlsl MinDiff /
// ReconstructNormal (read 12-21); first in L. Bavoil, M. Sainz, "Image-Space Horizon-Based Ambient Occlusion", NVIDIA 2008]
// [OURS: the step with the smaller |dz| where MinDiff takes the shorter 3D step (dot(V1, V1) < dot(V2, V2)); the code
// sss_upsample had, its bytes kept]); 0 where there is none (the sky on both sides).
float3 ViewNormal(int2 pixel, float3 position)
{
  const int2 last = int2(g_sss_render_size) - 1;
  const float3 left = ViewPosition(int2(max(pixel.x - 1, 0), pixel.y));
  const float3 right = ViewPosition(int2(min(pixel.x + 1, last.x), pixel.y));
  const float3 up = ViewPosition(int2(pixel.x, max(pixel.y - 1, 0)));
  const float3 down = ViewPosition(int2(pixel.x, min(pixel.y + 1, last.y)));
  const float3 across = (pixel.x == last.x || (pixel.x > 0 && abs(position.z - left.z) < abs(right.z - position.z))) ? position - left : right - position;
  const float3 along = (pixel.y == last.y || (pixel.y > 0 && abs(position.z - up.z) < abs(down.z - position.z))) ? position - up : down - position;
  const float3 normal = cross(across, along);
  const float length_squared = dot(normal, normal);
  return (length_squared > 0.f) ? normal * (rsqrt(length_squared) * ((dot(normal, position) > 0.f) ? -1.f : 1.f)) : 0.f;
}

#endif  // SRC_GAMES_TWATTILA_SSS_VIEW_HLSLI_
