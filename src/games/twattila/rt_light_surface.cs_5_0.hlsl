/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Path-Traced Torch Light's light surface (torch_di.hpp, at the frame's first main-view point-light draw): the G-buffer's
// channels 1-3 as that draw binds them (its pixel shader's t0-t2) and its live stencil (a copy of the draw's
// depth-stencil: the game's own or the add-on's, torch_di.hpp) packed into the helper's light surface (dlaa_bridge.h
// rt_light_surface; rt_di_surface.hlsli DiLight unpacks it): x, y, z channels 1-3 as RGBA8, r in the low byte; w the
// pixel's light model, and LIGHT_SURFACE_SHEET on cloth and sails that light goes through.
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:73 RAB_GetGBufferSurface, the G-buffer surface the DI passes read,
// one texel a pixel.
// ours: the game's own bytes and stencil, not a re-encoding: the helper's light replaces the game's in DI pixels, so it
// reads what the game's point-light shaders read (their channel views are 8-bit UNORM: the bytes come back exactly).

#include "./material_id.hlsli"

Texture2D<float4> gbuffer_channel_1 : register(t0);
Texture2D<float4> gbuffer_channel_2 : register(t1);
Texture2D<float4> gbuffer_channel_3 : register(t2);
Texture2D<uint2> depth_stencil : register(t3);  // X24_TYPELESS_G8_UINT: the stencil in .g
RWTexture2D<uint4> light_surface : register(u0);

cbuffer pack : register(b0) {
  uint2 render_size;  // the render rect: the helper reads no texel past it
};

uint PackUnorm(float4 value) {
  const uint4 bytes = uint4(round(saturate(value) * 255.f));
  return bytes.r | (bytes.g << 8u) | (bytes.b << 16u) | (bytes.a << 24u);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= render_size)) return;
  const int3 texel = int3(id.xy, 0);
  const uint stencil = depth_stencil.Load(texel).g;
  // ours: the model is the game's own light selector, stencil & 3 (its slm draws test ref 1, skinlm ref 3, read mask 3:
  // tw_point_light.hlsli TW_POINT_LIGHT_SLM / TW_POINT_LIGHT_SKIN); 0 and 2: no point light lights the pixel.
  light_surface[id.xy] = uint4(PackUnorm(gbuffer_channel_1.Load(texel)), PackUnorm(gbuffer_channel_2.Load(texel)),
                               PackUnorm(gbuffer_channel_3.Load(texel)), (stencil & 3u) | (MaterialIsSheet(stencil) ? LIGHT_SURFACE_SHEET : 0u));
}
