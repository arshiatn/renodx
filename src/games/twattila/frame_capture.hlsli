/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// frame_capture.hpp: the upgraded frame for the game's copy into an 8-bit texture. The 8-bit render target stores each
// value as the game's own 8-bit frame stored the same shader output: clamped to 0-1 and rounded (D3D11.3 functional spec
// 3.2.3.6 FLOAT -> UNORM).
Texture2D<float4> t0 : register(t0);

float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_TARGET {
  return t0.Load(int3(int2(pos.xy), 0));
}
