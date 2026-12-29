/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Ray-traced reflections and specular occlusion in the games' reflection passes (rt_scene.hpp BindReflections; the
// helper's rt_path.hlsli traces them at the render pixels): t47 the rays' light and the share of samples that met a
// surface (bound only with Ray-Traced Reflections on), t46 the open share of the occlusion's rays (bound with Specular Occlusion on;
// 1 where the reflections were traced). Where the rays met something their light replaces the screen-space march; the
// game's environment, dimmed by t46, stays for the rest (the sky; the rougher surfaces they leave to it).
// Attila (RENODX_ATTILA_REFLECT, its shared.h) also has the whole reflections (rt_reflection_flags.y): rays at every
// roughness, the sky from the game's cube along them, t47's a then the mark "the rays' own light stands here": 0, 1, or 2 with
// its material in it (dlaa_bridge.h RT_REFLECTION_MATERIAL).
#ifndef SRC_GAMES_TWATTILA_RT_REFLECTION_HLSLI_
#define SRC_GAMES_TWATTILA_RT_REFLECTION_HLSLI_

#ifdef RENODX_ATTILA_REFLECT
#include "./rr_specular.hlsli"
#endif

Texture2D<float4> t_rt_reflection : register(t47);
Texture2D<float> t_rt_specular_occlusion : register(t46);
cbuffer rt_reflection_flags : register(b10) {
  // x 1: traced from the water's own depth and normal; y bit 1: whole reflections, t47's a the mark, bit 2: the rays' lobe is
  // GlossRoughness's, Squared Lobe (rt_core.hpp BindReflections; unbound 0), bit 4: RtNvidiaShine's (ssr_nvidia.hpp). Attila's (ssr_nvidia.hpp): z 1: NVIDIA's
  // screen-space reflections stand in the game's second blur, 2: that blur and the first take their centre alone; w: the full-size chain's last level.
  uint4 rt_reflection_flags;
};

static const float RT_REFLECTION_ROUGH_LIMIT = 0.75f;  // rt_path.hlsli ROUGH_LIMIT: smoother surfaces have the rays' reflection
#ifdef RENODX_ATTILA_REFLECT
static const float RT_MATERIAL_MARK = 1.75f;  // t47's a above it is the mark 2: the split's share of one frame reads up to 1.63 (rt_path.hlsli)
#endif

// Whether the water (drawn after the G-buffer the rays start from) has its own reflections from them.
bool RtWaterReflections() {
  return rt_reflection_flags.x != 0u;
}

bool RtReflectionsBound() {
  uint width, height;
  t_rt_reflection.GetDimensions(width, height);
  return width != 0u;
}

// Whether the rays' own light stands at a render pixel of this roughness: no occlusion and no blur over it.
bool RtTracedHere(float2 render_pixel, float roughness) {
#ifdef RENODX_ATTILA_REFLECT
  if ((rt_reflection_flags.y & 1u) != 0u) return t_rt_reflection.Load(int3(render_pixel, 0)).a > 0.5f;
  // `roughness` is 1 - the gloss: the helper holds its own reading of it against the limit.
  if ((rt_reflection_flags.y & 2u) != 0u) roughness = GlossRoughness(1.f - roughness);
#endif
  return roughness <= RT_REFLECTION_ROUGH_LIMIT;
}

// Whether the whole reflections stay out of a pass: `pass_flags` its g_flags (the game's developer switch; the same value
// in the reflection pass and its blurs). With reflectance 1 (4), colour 1 (8) or gloss 1 (16) forced the mark does not
// hold, as the weight behind it was worked out without them.
bool RtWholeBarred(int pass_flags) {
#ifdef RENODX_ATTILA_REFLECT
  return (rt_reflection_flags.y & 1u) != 0u && (pass_flags & 28) != 0;
#else
  return false;
#endif
}

// Whether NVIDIA's screen-space reflections are laid over this pass's environment later (ssr_nvidia.hlsli): it marches none.
bool SsrNvidiaBound() {
#ifdef RENODX_ATTILA_REFLECT
  return rt_reflection_flags.z == 1u;
#else
  return false;
#endif
}

#ifdef RENODX_ATTILA_REFLECT
// Whether a pixel mirrors the filtered sky (sky_filter.hlsli): land no ray lights, under NVIDIA's or AMD's screen-space reflections. The
// pass and its blurs ask alike. `material_flags`: the G-buffer's third target's w x 255 (4: water).
bool RtFilteredSky(uint material_flags, int pass_flags) {
  return SsrNvidiaBound() && (material_flags & 4u) == 0u && (!RtReflectionsBound() || RtWholeBarred(pass_flags));
}

// Whether such a pixel's reflection takes NVIDIA's strength (ssr_nvidia.hlsli SsrNvidiaShine): the second blur's to lay on. At full size the pass
// hands it the view's cosine and the reflectance (o2), and its occlusion alone in o1.y.
bool RtNvidiaShine(uint material_flags, int pass_flags) {
  return (rt_reflection_flags.y & 4u) != 0u && RtFilteredSky(material_flags, pass_flags);
}

#include "./water_lobe.hlsli"
Texture2D<uint2> t_water_lobe : register(t51);  // Far Water From Waves (ssr_nvidia.hpp HoldRays); unbound: 0

// A river's waves (water_lobe.hlsli) at a render pixel where the rays' light is theirs too; else 0.
uint2 RtRiverWaves(float2 render_pixel) {
  const uint2 waves = t_water_lobe.Load(int3(render_pixel, 0));
  return ((rt_reflection_flags.y & 1u) != 0u && RtWaterReflections() && RtTracedHere(render_pixel, 0.f)) ? waves : 0u;
}

// The pass's amount of reflection at a render pixel: `amount`, its own at the pixel's one wave, or a river's waves' together. `view`: to the eye.
float RtWaterAmount(float2 render_pixel, float3 view, float reflectance, float roughness, float amount) {
  const uint2 waves = RtRiverWaves(render_pixel);
  [branch]
  if (waves.x != 0u) {
    amount = WaterAmount(UnpackWaterLobe(waves), view, reflectance, roughness);
  }
  return amount;
}
#endif

// The environment by the open share of the occlusion's rays (1 when the occlusion is not bound).
float3 RtOccludedEnvironment(float2 render_pixel, float3 environment) {
  uint width, height;
  t_rt_specular_occlusion.GetDimensions(width, height);
  return (width != 0u) ? environment * t_rt_specular_occlusion.Load(int3(render_pixel, 0)) : environment;
}

// The reflection at a render pixel: the rays' light for the share that met a surface, `environment` for the rest.
float3 RtReflection(float2 render_pixel, float3 environment) {
  const float4 traced = t_rt_reflection.Load(int3(render_pixel, 0));
#ifdef RENODX_ATTILA_REFLECT
  // The blurs take that light from t47 themselves (RT_BLUR_MATERIAL). None here: a tap of the water's own reflection beside it
  // (RtLitTap) would take it, Fresnel in it, for a whole one.
  if (traced.a > RT_MATERIAL_MARK) return 0.f;
#endif
  return traced.rgb * traced.a + environment * (1.f - traced.a);
}

#endif  // SRC_GAMES_TWATTILA_RT_REFLECTION_HLSLI_
