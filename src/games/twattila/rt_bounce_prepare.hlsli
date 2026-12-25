/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A host's own ray tracing shader (its ray_tracing.hpp; Expeditions: Rome's 0x7A1E0D48, Divinity 2's rt_bounce_prepare
// include this), not a game replacement registration: the ray-traced light bounce's prepared light, the light leaving what the camera sees (the scene colour right after the sun's deferred light draw),
// one texel per scale x scale render pixels (the average of their finite ones; past the picture's edge its last pixel).
#include "./stored_float.hlsli"

Texture2D<float4> scene : register(t0);

cbuffer prepare : register(b0) {
  uint4 sizes;      // xy the bounce texels, zw the render size
  float4 settings;  // y the render pixels per texel each way (1, 2 or 4)
};

float4 main(float4 position : SV_Position) : SV_Target {
  const int scale = int(settings.y);
  const int2 pixel = int2(position.xy) * scale;
  const int2 last = int2(sizes.zw) - 1;
  float3 light = 0.f;
  float counted = 0.f;
  for (int y = 0; y < scale; ++y) {
    for (int x = 0; x < scale; ++x) {
      const float3 color = scene.Load(int3(min(pixel + int2(x, y), last), 0)).rgb;
      if (all(isfinite(color))) {
        light += max(color, 0.f);
        counted += 1.f;
      }
    }
  }
  return float4(NearestR11G11B10(light / max(counted, 1.f)), 1.f);
}
