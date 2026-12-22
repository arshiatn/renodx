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
// (squares; fade: the squared distance fade toward the baked shadows). Its View and light constants are the draw's own.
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
  float whole_scene;       // x squared
  float light_function;    // z squared
  float static_shadowing;  // the baked shadows
  float fade;              // 0 the whole-scene shadows, 1 the baked ones
};

SunShadowing ReadSunShadowing(int3 pixel) {
  SunShadowing sun;
  const float4 stored = attenuation.Load(pixel);
  sun.whole_scene = stored.x * stored.x;
  sun.light_function = stored.z * stored.z;
  // The baked shadows: GBufferE unless the flags skip it (bit 1: none, bit 2 with it: zero).
  const uint flags = uint(round(gbuffer_b.Load(pixel).a * 255.f));
  sun.shading_model = flags & 15u;
  float4 precomputed = gbuffer_e.Load(pixel);
  if ((flags & 32u) != 0u) precomputed = ((flags & 64u) != 0u) ? 0.f : 1.f;
  sun.static_shadowing = lerp(1.f, dot(precomputed, shadow_map_channel_mask), dot(shadow_map_channel_mask, 1.f));
  const float device_z = depth.Load(pixel);
  const float4 transform = view[61];
  const float scene_depth = device_z * transform.x + transform.y + 1.f / (device_z * transform.z - transform.w);
  const float fade = saturate(scene_depth * distance_fade.x + distance_fade.y);
  sun.fade = fade * fade;
  return sun;
}

// The attenuation (x and z; y and w stay) whose surface shadow is `surface` x z and whose transmission shadow is the
// game's x `transmission` (surface <= transmission). x takes all it can: z darkens the transmission too, so what the
// fade toward the baked shadows keeps from x goes into z, and only there the transmission darkens with it.
float4 WriteSunShadowing(SunShadowing sun, float surface, float transmission) {
  // Hair in full shadow has neither: 0, not 0 / 0.
  const float wanted = (transmission > 0.f) ? min(surface / transmission, 1.f) : 0.f;
  const float whole_scene = saturate((wanted - sun.static_shadowing * sun.fade) / max(1.f - sun.fade, 1e-4f));
  const float reached = lerp(whole_scene, sun.static_shadowing, sun.fade);
  // Where x reaches it, a full shadow too (0), z keeps the transmission's light.
  const float rest = (reached > wanted) ? wanted / reached : 1.f;
  return float4(sqrt(whole_scene), 1.f, sqrt(sun.light_function * transmission * rest), 1.f);
}

#endif  // SRC_GAMES_EXPEDITIONSROME_SUN_ATTENUATION_HLSLI_
