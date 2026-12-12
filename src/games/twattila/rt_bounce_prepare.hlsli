/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A host's own ray tracing shader (its ray_tracing.hpp; Expeditions: Rome's 0x7A1E0D48, Divinity 2's rt_bounce_prepare
// include this), not a game replacement registration: the ray-traced light bounce's prepared light, the light leaving what the camera sees (the scene colour right after the sun's deferred light draw),
// one texel per scale x scale render pixels (their average; non-finite ones left out).
#include "./float_grid.hlsli"

Texture2D<float4> scene : register(t0);

cbuffer prepare : register(b0) {
  uint4 sizes;      // xy the bounce texels, zw the render size
  float4 settings;  // y the render pixels per texel each way (1, 2 or 4)
};

float4 main(float4 position : SV_Position) : SV_Target {
  const int scale = int(settings.y);
  const int2 pixel = int2(position.xy) * scale;
  float3 light = 0.f;
  for (int y = 0; y < scale; ++y) {
    for (int x = 0; x < scale; ++x) {
      const float3 color = scene.Load(int3(pixel + int2(x, y), 0)).rgb;
      light += all(isfinite(color)) ? max(color, 0.f) : 0.f;
    }
  }
  // On R11G11B10F's grid to nearest even before its store, which rounds toward zero (float_grid.hlsli; R-1624).
  // CONTROL_LIGHT_GRID_RAW (tests only): the plain store.
#if defined(CONTROL_LIGHT_GRID_RAW)
  return float4(light / float(scale * scale), 1.f);
#else
  return float4(FloatGridRound(light / float(scale * scale), FLOAT_GRID_R11G11B10), 1.f);
#endif
}
