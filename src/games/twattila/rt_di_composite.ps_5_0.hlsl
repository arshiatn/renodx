/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Path-Traced Torch Light's composite (torch_di.hpp): the helper's two DI textures added into the game's point-light
// accumulation at the frame's first main-view slm light draw, drawn with the add-on's full-screen triangle
// (light_bounce_vs) and that draw's own target and viewport: the slm DI light plus the skinlm DI light, no ambient
// occlusion on either. Blend ONE / ONE on rgb, the game's alpha kept.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/CompositingPass.hlsl:100 the DI illumination added into the output
// in one full-screen pass, no ambient occlusion on it.
// ours: no test of whether the helper ran DI: the add-on clears both textures before each DI request (torch_di.hpp), so
// a frame the helper did not light adds 0 (its answer comes a request later, after this draw).

Texture2D<float3> di_light[2] : register(t40);  // [0] slm, [1] skinlm (rt_di_shade.hlsl DiStore)

float4 main(float4 position : SV_Position) : SV_Target0 {
  const int3 texel = int3(position.xy, 0);
  return float4(di_light[0].Load(texel) + di_light[1].Load(texel), 0.f);
}
