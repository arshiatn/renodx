/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What the tone mapper (resolve.hlsli, its inputs still bound) multiplies the scene by, for the upscaler's next frame: the
// auto exposure x cb0[1].z. Without its boost of the shadows, which depends on the pixel.
StructuredBuffer<float4> t_auto_exposure : register(t1);
RWTexture2D<float> u_exposure : register(u0);
cbuffer resolve_constants : register(b0) {
  float4 g_resolve[2];
}

[numthreads(1, 1, 1)]
void main() {
  const float exposure = g_resolve[1].z * t_auto_exposure[0].x;
  // A value the upscaler can't use keeps the last one.
  if (exposure > 0.f && exposure < 65504.f) u_exposure[uint2(0, 0)] = exposure;
}
