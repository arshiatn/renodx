/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What the tone mapper (t00, its inputs still bound) multiplies the scene by, for the upscaler's next frame: its brightness squared.
struct AutoExposure {
  float tone_mapper_brightness;
};
StructuredBuffer<AutoExposure> t_auto_exposure : register(t4);
RWTexture2D<float> u_exposure : register(u0);
cbuffer tone_mapping : register(b3) {
  float g_tone_mapping_brightness;
  float g_tone_mapping_burn;
  int g_use_auto_exposure;
}

[numthreads(1, 1, 1)]
void main() {
  const float brightness = g_use_auto_exposure ? t_auto_exposure[0].tone_mapper_brightness : g_tone_mapping_brightness;
  const float exposure = brightness * brightness;
  // A value the upscaler can't use keeps the last one.
  if (exposure > 0.f && exposure < 65504.f) u_exposure[uint2(0, 0)] = exposure;
}
