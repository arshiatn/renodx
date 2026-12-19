/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// DLSS below 100%, after the tone mapper (anti_aliasing.hpp UpscaleDepth): the scene's depth (a copy, t0) holds the
// render size's picture in its top-left corner; stretched over the whole target (nearest) for the game's 3D sprites
// drawn at the display's size against it (the unit markers above the units). [OURS: the stretch. NVIDIA has no form for
// it: the guide (DLSS Programming Guide 310.9.16 3.1.1) has the passes after DLSS work at the display's size, and DLSS
// gives no depth there. Nearest, because a depth blended over an edge belongs to neither surface.]
Texture2D<float> t_depth : register(t0);

cbuffer depth_upscale : register(b0)
{
  float4 g_depth_share;  // xy: the render size over the display's; zw: this frame's jitter in render pixels (x right, y down)
}

float main(float4 position : SV_Position) : SV_Depth
{
  // The scene was drawn moved by the jitter, the sprites are not: read where the jitter moved this pixel's surface to,
  // inside the render size's corner.
  float2 size;
  t_depth.GetDimensions(size.x, size.y);
  const int2 last = int2(round(size * g_depth_share.xy)) - 1;
  return t_depth.Load(int3(clamp(int2(floor(position.xy * g_depth_share.xy + g_depth_share.zw)), 0, last), 0));
}
