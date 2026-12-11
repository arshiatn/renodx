/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Path-Traced Torch Light's composite (torch_di.hpp): the helper's two DI textures added into the game's point-light
// accumulation at the frame's first main-view slm light draw, drawn with the add-on's full-screen triangle
// (light_bounce_vs) and that draw's own target, viewport, camera (b0), render scale (b12) and SSAO (t4, s0): the slm DI
// light times the SSAO the slm shaders multiply (shaders/pointlight00: o0 = ssao.x x light), plus the skinlm DI light
// (the skinlm shaders take none). Blend ONE / ONE on rgb, the game's alpha kept.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/CompositingPass.hlsl:100 the DI illumination added into the output
// in one full-screen pass.
// ours: no test of whether the helper ran DI: the add-on clears both textures before each DI request (torch_di.hpp), so
// a frame the helper did not light adds 0 (its answer comes a request later, after this draw).
#include "./render_scale.hlsli"

cbuffer camera_VS_PS : register(b0) {
  float4 g_screen_size : packoffset(c27);
  float g_vpos_texel_offset : packoffset(c28);
}

SamplerState s_ssao_s : register(s0);
Texture2D<float4> s_ssao : register(t4);
Texture2D<float3> di_light[2] : register(t40);  // [0] slm, [1] skinlm (rt_di_shade.hlsl DiStore)

float4 main(float4 position : SV_Position) : SV_Target0 {
  // The slm shaders' SSAO sample, their operations in their order (shaders/pointlight00 r0, r5).
  const float2 pixel = g_vpos_texel_offset + position.xy;
  const float2 uv = g_screen_size.zw * pixel;
  // The AO blur draws its whole target below 100% (view_share.hpp RegionRead::whole), as pointlight00 reads it.
  const float ssao = s_ssao.Sample(s_ssao_s, uv / DrawRenderShare()).x;
  const int3 texel = int3(position.xy, 0);
  return float4(di_light[0].Load(texel) * ssao + di_light[1].Load(texel), 0.f);
}
