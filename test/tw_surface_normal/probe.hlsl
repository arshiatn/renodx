/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's middle dispatch: the helper's surface normal of every pixel, from this frame's places, or (LAST_FRAME) from last
// frame's as rt_cache_fill.cs_6_5.hlsl asks for it.
#include "../../src/games/twattila/dlaa_helper/rt_scene.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_camera.hlsli"

RWTexture2D<float4> normals : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= width || id.y >= height) return;
  const int2 pixel = int2(id.xy);
#if defined(LAST_FRAME)
  const float4 position = KeptPosition(id.xy);
  normals[id.xy] = float4((position.w > 0.f) ? SurfaceNormalBy(pixel, int2(width, height), position, KeptNeighbours(pixel), previous_view_projection, history_step.xyz) : 0.f, 0.f);
#else
  const float4 position = positions[id.xy];
  normals[id.xy] = float4((position.w > 0.f) ? SurfaceNormal(pixel, position) : 0.f, 0.f);
#endif
}
