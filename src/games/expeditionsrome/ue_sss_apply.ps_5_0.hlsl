/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Screen-space shadows (ue_effects.hpp): Bend's occlusion into Unreal's light attenuation before the sun's deferred light
// draw (red and blue only), by the rule that light shader (0xC38C91CD) has for its own contact shadows, which Bend's stand
// in for: the surface's light x s; the light through subsurface materials x (0.5 + 0.5 s), through hair (shading model 7)
// x s, the eyes' (9) not at all.
#include "./sun_attenuation.hlsli"

Texture2D<float> occlusion : register(t4);  // 1 - Bend's shadow term (the scene depth's size)

float4 main(float4 position : SV_Position) : SV_Target {
  const int3 pixel = int3(position.xy, 0);
  const SunShadowing sun = ReadSunShadowing(pixel);
  const float shadow = saturate(1.f - occlusion.Load(pixel));
  const float transmission = (sun.shading_model == 9u) ? 1.f : ((sun.shading_model == 7u) ? shadow : 0.5f + 0.5f * shadow);
  return WriteSunShadowing(sun, lerp(sun.whole_scene, sun.static_shadowing, sun.fade) * shadow, transmission);
}
