/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A cut-out's mask on its way to the rays (bridge_replay.hpp CopyMasks): the alpha of level 0 of a texture, or of one cell of it,
// four texels side by side in a pixel (D3D9Ex and D3D11 share no one-channel 8-bit format).
sampler2D source : register(s0);
float4 cell : register(c0);  // its corner in the texture, in texels; the size of a texel

float4 main(float2 pixel : VPOS) : COLOR0 {
  float4 alpha;
  [unroll] for (int i = 0; i < 4; ++i) {
    alpha[i] = tex2Dlod(source, float4((cell.xy + float2((pixel.x * 4.f) + i, pixel.y) + 0.5f) * cell.zw, 0.f, 0.f)).w;
  }
  return alpha;
}
