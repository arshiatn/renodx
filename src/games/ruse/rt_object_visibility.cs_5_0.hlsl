/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Ray-traced object shadows (ray_tracing.hpp): the helper's sun visibility (R8, the bridge's top-left) into the RGBA16F
// texture the object shaders read at s15: their shadow-map factor becomes itself x alpha + x (patched_shaders.h: `mad rD,
// rT.w, rD, rT.x`). With the rays replacing the maps (`mode.y` 1), which then hold the forests' sprites alone: the
// visibility x the maps' factor, two sets of casters. Else the visibility in the factor's place only where the rays found
// the sun blocked (below `mode.x`): no shadow of the game's maps is lost, the rays add the ones the maps miss.
Texture2D<float> visibility : register(t0);
RWTexture2D<float4> object_visibility : register(u0);

cbuffer object_settings : register(b0) {
  float4 mode;  // x: the visibility below which the rays are taken alone; y 1: the rays x the maps everywhere
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint width;
  uint height;
  object_visibility.GetDimensions(width, height);
  if (any(id.xy >= uint2(width, height))) return;
  const float sun = visibility[id.xy];
  object_visibility[id.xy] = (mode.y != 0.f) ? float4(0.f, 0.f, 0.f, sun) : ((sun < mode.x) ? float4(sun, 0.f, 0.f, 0.f) : float4(0.f, 0.f, 0.f, 1.f));
}
