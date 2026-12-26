/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila ray tracing (rt_core.hpp TorchDiLightDraw): the sun's occlusion for the game's deferred sun draws (t49) in a frame whose sun
// was in the torches' memory: 1 - K, the memory's share of the sun at the pixel (dlaa_bridge.h rt_sun_share x; 0 where the pixel's one
// pick was a torch, above 1 where it was the sun). Where no share came (below 0: the add-on's clear before the request, which the
// helper refused, lost or did not answer) the exact ray's visibility in its place, today's sun.
Texture2D<float> visibility : register(t0);
Texture2D<float2> share : register(t1);
RWTexture2D<float> occlusion : register(u0);

cbuffer rt_sun_share : register(b0)
{
  uint4 size;  // xy the render size
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  uint2 target;
  occlusion.GetDimensions(target.x, target.y);
  if (any(id.xy >= target)) return;
  float received = 1.f;
  if (all(id.xy < size.xy)) {
    received = share[id.xy].x;
    if (received < 0.f) received = visibility[id.xy];
  }
  occlusion[id.xy] = 1.f - received;
}
