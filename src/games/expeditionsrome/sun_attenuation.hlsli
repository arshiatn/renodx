/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sun's shadowing as Unreal's deferred light shader (0xC38C91CD) reads it from the light attenuation, and what to write
// there so that it comes out as wanted: for the shadows that go into the attenuation before that draw (0x7A1E0D45: the
// rays'; ue_sss_apply: Bend's). The attenuation holds square roots: x the whole-scene shadow maps', y theirs through
// subsurface materials, z light function x per-object, w per-object through subsurface. The light shader's
//   surface shadow       lerp(x, static, fade) x z
//   transmission shadow  min(lerp(y, static, fade), w) x z   (subsurface materials' light from behind)
// (squares; fade: the squared distance fade toward the baked shadows). What is written holds the fade already: the draw gets
// its light constants with a fade of 0 (0x7A1E0D43, contact_shadows.hpp), so each channel says one thing at every distance.
// Its View and light constants here are the game's own.
#ifndef SRC_GAMES_EXPEDITIONSROME_SUN_ATTENUATION_HLSLI_
#define SRC_GAMES_EXPEDITIONSROME_SUN_ATTENUATION_HLSLI_

Texture2D<float4> attenuation : register(t0);  // a copy of the game's
Texture2D<float> depth : register(t1);         // device Z
Texture2D<float4> gbuffer_b : register(t2);    // a: shading model | flags << 4 (/ 255)
Texture2D<float4> gbuffer_e : register(t3);    // precomputed shadow factors

cbuffer View : register(b0) {
  float4 view[62];  // [61] InvDeviceZToWorldZTransform
};

cbuffer DeferredLightUniforms : register(b1) {
  float4 shadow_map_channel_mask;
  float4 distance_fade;  // xy DistanceFadeMAD
};

struct SunShadowing {
  uint shading_model;
  float surface;              // the whole-scene shadows, faded to the baked ones
  float transmission;         // the same through subsurface materials
  float light_function;       // x per-object
  float object_transmission;  // per-object through subsurface materials
  float baked;                // the baked shadows as far as the game fades to them (1: no fade)
};

SunShadowing ReadSunShadowing(int3 pixel) {
  SunShadowing sun;
  const float4 stored = attenuation.Load(pixel);
  const float4 shadow = stored * stored;
  // The baked shadows: GBufferE unless the flags skip it (bit 1: none, bit 2 with it: zero).
  const uint flags = uint(round(gbuffer_b.Load(pixel).a * 255.f));
  sun.shading_model = flags & 15u;
  float4 precomputed = gbuffer_e.Load(pixel);
  if ((flags & 32u) != 0u) precomputed = ((flags & 64u) != 0u) ? 0.f : 1.f;
  const float static_shadowing = lerp(1.f, dot(precomputed, shadow_map_channel_mask), dot(shadow_map_channel_mask, 1.f));
  const float device_z = depth.Load(pixel);
  const float4 transform = view[61];
  const float scene_depth = device_z * transform.x + transform.y + 1.f / (device_z * transform.z - transform.w);
  const float fade_root = saturate(scene_depth * distance_fade.x + distance_fade.y);
  const float fade = fade_root * fade_root;
  sun.surface = lerp(shadow.x, static_shadowing, fade);
  sun.transmission = lerp(shadow.y, static_shadowing, fade);
  sun.light_function = shadow.z;
  sun.object_transmission = shadow.w;
  sun.baked = lerp(1.f, static_shadowing, fade);
  return sun;
}

// The attenuation's four channels, for the light's draw without a fade.
float4 WriteSunShadowing(SunShadowing sun) {
  return sqrt(saturate(float4(sun.surface, sun.transmission, sun.light_function, sun.object_transmission)));
}

#endif  // SRC_GAMES_EXPEDITIONSROME_SUN_ATTENUATION_HLSLI_
