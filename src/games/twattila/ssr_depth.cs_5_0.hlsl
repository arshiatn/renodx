/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's screen-space reflections (ssr_nvidia.hpp), the first level of their depth pyramid: 1 / view depth of the game's
// depth (t0), 0 for the sky. It is linear on the screen as NVIDIA's near / view depth is, and no line of the march sees the
// factor between them.
cbuffer camera_VS_PS : register(b0)
{
  float4x4 projection : packoffset(c5);
}

Texture2D<float> t_depth : register(t0);
RWTexture2D<float> t_rw_level : register(u0);

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  uint2 size;
  t_rw_level.GetDimensions(size.x, size.y);
  if (any(pixel >= size)) return;
  const float depth = t_depth.Load(int3(pixel, 0));
  t_rw_level[pixel] = (depth < 1.f) ? ((depth - projection._m22) / projection._m32) : 0.f;
}
