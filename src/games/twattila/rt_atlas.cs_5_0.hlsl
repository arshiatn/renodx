/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Total War ray tracing (rt_scene.hpp): a leaf material's opacity mask (its diffuse map's alpha, any format) into a
// slice of the atlas the helper tests ray hits against (dlaa_bridge.h RT_ATLAS_SIZE square, bilinear from the mip
// nearest that size, wrapping as the leaves sample).
Texture2D<float4> source : register(t0);
// rt_core AtlasScale: the material register the game multiplies the alpha by before its test (Tales' masked prepass).
Buffer<float4> alpha_scale : register(t1);
SamplerState linear_wrap : register(s0);
RWTexture2DArray<unorm float> atlas : register(u0);

cbuffer rt_atlas : register(b0)
{
  uint slice;
  float mip;
  uint size;
  uint scale_component;  // alpha_scale's component + 1 (0: the alpha as it is)
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  if (any(id.xy >= size)) return;
  const float2 uv = (float2(id.xy) + 0.5f) / (float)size;
  float alpha = source.SampleLevel(linear_wrap, uv, mip).w;
  // Ours: the scale after the filtering (both linear, so the same texel as the game's alpha x scale filtered); the unorm
  // store saturates, and the helper's cut-off (0.3333 here) below 1 makes that test the game's.
  if (scale_component != 0u) alpha *= alpha_scale[0][scale_component - 1u];
  atlas[uint3(id.xy, slice)] = alpha;
}
