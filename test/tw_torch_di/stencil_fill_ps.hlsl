/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp TimeFrame: a recorded depth-stencil drawn, not uploaded, so the GPU stores it as it stores the game's: `bit` 0
// writes the depth, then one draw a stencil bit writes where the recorded stencil has it (the test's REPLACE, that bit's
// write mask).
Texture2D<float> depth : register(t0);
Texture2D<uint2> stencil : register(t1);  // X24_TYPELESS_G8_UINT: the stencil in .g
cbuffer fill : register(b0) {
  uint bit;
};

float main(float4 position : SV_Position) : SV_Depth {
  const int3 texel = int3(position.xy, 0);
  if (bit != 0u && (stencil.Load(texel).g & bit) == 0u) discard;
  return depth.Load(texel);
}
