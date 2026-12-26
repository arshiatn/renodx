/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_WATER_LOBE_HLSLI_
#define SRC_GAMES_TWATTILA_WATER_LOBE_HLSLI_

// Far Water From Waves: what a river's shader says of its waves in a pixel (water_effects.hpp PatchWaterWidths writes the two words; 0: not this
// water). `normal` is the mean's, in the level world (y up). `spread` is the root of the slopes' covariance along the world's x and z:
// slope x = spread.x t, slope z = spread.y t + spread.z u with t and u two independent numbers of deviation 1.
// Flatter Waves (PatchFlatWaves): one wave of no spread, its normal NVIDIA's. The waves' own spread never stores 0 along x (it is at least 1e-5 wide).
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

// Whether the pixel's water is Flatter Waves'.
bool FlatWaves(WaterLobe lobe) {
  return lobe.spread.x == 0.f;
}

// The one roughness a guide has room for: the larger of the two axes [NV: Kaplanyan, Hill, Patney, Lefohn, "Filtering Distributions of Normals for
// Shading Antialiasing", HPG 2016, 5.4]. Beckmann's alpha is sqrt(2) deviations, the linear roughness its root.
float WaterGuideRoughness(WaterLobe lobe) {
  const float3 spread = lobe.spread;
  return pow(2.f * max(spread.x * spread.x, dot(spread.yz, spread.yz)), 0.25f);
}

// The amount of reflection a river's waves have together in a pixel: the game's own (ssr01_0x47D75349: `reflectance` rising with the tenth power)
// over 5 x 5 slopes, each by the area it shows [NV: WaveWorks 2.2.0 OceanSurfacePS.hlsl:393-407, the amount averaged over the slopes (her closed form
// is for the fifth power; this curve needs the sum); :509-541, the slopes]. `view`: to the eye. A ray that would go down is folded up at the level
// water, as the river's shader does before it writes its normal.
// Flatter Waves: the curve once, at the one wave's own mirrored ray as it was before it was turned up [NV: Godot fork 49a825d
// shaders/raytracing/brdf_inc.glsl:1026-1028: a ray mirrored at the plane keeps the weight it was drawn with; :898, its cosine at least 1e-5, also
// where the wave looks away]; -view.ray = 1 - 2 (n.view)^2.
float WaterAmount(WaterLobe lobe, float3 view, float reflectance, float roughness) {
  const float rise = (saturate(60.f * reflectance) - reflectance) * sqrt(cos(1.53938043f * roughness));
  if (FlatWaves(lobe)) {
    const float n_dot_v = max(dot(lobe.normal, view), 0.00001f);
    return reflectance + rise * pow(max(1.f - 2.f * n_dot_v * n_dot_v, 0.f), 10.f);
  }
  const float2 mean = lobe.normal.xz / lobe.normal.y;
  float amount = 0.f;
  float sum = 0.f;
  for (uint index = 0u; index < 25u; ++index) {
    const float2 at = float2(index % 5u, index / 5u) * 0.9f - 1.8f;
    const float3 up = float3(mean.x + lobe.spread.x * at.x, 1.f, mean.y + lobe.spread.y * at.x + lobe.spread.z * at.y);
    const float weight = exp(-0.5f * dot(at, at)) * max(dot(view, up), 0.001f);
    const float3 ray = reflect(-view, normalize(up));
    amount += weight * (reflectance + rise * pow(max(-dot(view, float3(ray.x, abs(ray.y), ray.z)), 0.f), 10.f));
    sum += weight;
  }
  return amount / sum;
}

#endif  // SRC_GAMES_TWATTILA_WATER_LOBE_HLSLI_
