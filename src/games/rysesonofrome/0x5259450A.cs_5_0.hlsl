/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Private: what the game's tone mapper (tonemap.hlsli, its inputs still bound) multiplies the scene by, for the upscaler's
// next frame: its exposure from the 1x1 luminance, clamped, x HDRParams2.z x HDRParams2.y. Without the vignette, which
// depends on the pixel.
Texture2D<float4> t_luminance : register(t1);
RWTexture2D<float> u_exposure : register(u0);
cbuffer PER_BATCH : register(b0) {
  float4 HDRParams1 : packoffset(c0);
  float4 HDREyeAdaptation : packoffset(c3);
  float4 HDRParams0 : packoffset(c5);
  float4 HDRParams2 : packoffset(c7);
}

[numthreads(1, 1, 1)]
void main() {
  const float luminance = lerp(HDRParams1.x, t_luminance.Load(int3(0, 0, 0)).x, HDRParams0.x);
  const float target = 1.02999997f - (2.f / (2.f + log2(1.f + luminance)));
  const float exposure = min(HDREyeAdaptation.z, max(HDREyeAdaptation.y, target / luminance)) * HDRParams2.z * HDRParams2.y;
  // A value the upscaler can't use keeps the last one.
  if (exposure > 0.f && exposure < 65504.f) u_exposure[uint2(0, 0)] = exposure;
}
