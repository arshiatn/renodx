/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_WATER_LOBE_HLSLI_
#define SRC_GAMES_TWATTILA_WATER_LOBE_HLSLI_

// Far Water From Waves: what a river's shader says of its waves in a pixel (water_effects.hpp PatchWaterWidths writes the two words; 0: not this
// water). `normal` is the mean's, in the level world (y up). `spread` is the root of the slopes' covariance along the world's x and z:
// slope x = spread.x t, slope z = spread.y t + spread.z u with t and u two independent numbers of deviation 1.
struct WaterLobe {
  float3 normal;
  float3 spread;
};

WaterLobe UnpackWaterLobe(uint2 words) {
  WaterLobe lobe;
  lobe.normal.xz = (float2(words.x & 0xFFFFu, words.x >> 16u) - 32768.f) / 32767.f;
  lobe.normal.y = sqrt(saturate(1.f - dot(lobe.normal.xz, lobe.normal.xz)));
  lobe.spread = float3(float(words.y & 0x7FFu) / 4094.f, (float((words.y >> 11u) & 0x7FFu) - 1024.f) / 2046.f, float(words.y >> 22u) / 2046.f);
  return lobe;
}

// The one roughness a guide has room for: the larger of the two axes [NV: Kaplanyan, Hill, Patney, Lefohn, "Filtering Distributions of Normals for
// Shading Antialiasing", HPG 2016, 5.4]. Beckmann's alpha is sqrt(2) deviations, the linear roughness its root.
float WaterGuideRoughness(WaterLobe lobe) {
  const float3 spread = lobe.spread;
  return pow(2.f * max(spread.x * spread.x, dot(spread.yz, spread.yz)), 0.25f);
}

#endif  // SRC_GAMES_TWATTILA_WATER_LOBE_HLSLI_
