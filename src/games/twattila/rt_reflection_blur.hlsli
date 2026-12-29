/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The game's blur of its reflections (shaders/reflections_blur_*: two passes of 9 taps) where the rays traced the
// whole reflection (rt_reflection_flags.y): their light is one sample of the lobe or already denoised, and NVIDIA's
// reflections have no blur behind them (RTXPT Shaders/IntroSample/RTReflections.hlsl:13-14), so those pixels take the
// centre's light alone. Water keeps the game's blur, its own look; a river under Far Water From Waves less of it the more waves a pixel holds
// (RtRiverLight), under Flatter Waves none, as NVIDIA's. Without RENODX_ATTILA_REFLECT the three shaders are the game's code.
#ifndef SRC_GAMES_TWATTILA_RT_REFLECTION_BLUR_HLSLI_
#define SRC_GAMES_TWATTILA_RT_REFLECTION_BLUR_HLSLI_

#ifdef RENODX_ATTILA_REFLECT
#include "./rt_reflection.hlsli"

static const uint RT_BLUR_GAME = 0u;  // the game's taps
static const uint RT_BLUR_LIT = 1u;   // the game's taps without the pixels that hold no light (RtLitTap)
static const uint RT_BLUR_NONE = 2u;  // no tap: the rays' light
static const uint RT_BLUR_CENTRE = 3u;  // the centre's tap alone: a reflection already whole or denoised in the pass's target
static const uint RT_BLUR_MATERIAL = 4u;  // no tap and no factor: the rays' light with its material in it (t47's a 2)

// How a pixel is blurred. `material`: the G-buffer's third target's w (its flag 4: water, whose reflections stay the game's to blur, traced or
// not); `pass_flags`: g_flags.
uint RtBlur(float2 render_pixel, float material, int pass_flags) {
  // Water that keeps the game's own reflection: the rays' light there is the ground's under it, and so is its mark.
  const bool water = ((uint)floor(material * 255.f + 0.5f) & 4u) != 0u;
  const bool games_water = water && !RtWaterReflections();
  // The pixel's own mark before the chain's: the game's factor is over it already.
  if ((rt_reflection_flags.y & 1u) != 0u && !RtWholeBarred(pass_flags) && t_rt_reflection.Load(int3(render_pixel, 0)).a > RT_MATERIAL_MARK && !games_water) return RT_BLUR_MATERIAL;
  if (rt_reflection_flags.z == 2u) return RT_BLUR_CENTRE;
  // The filtered sky is as soft as the surface is rough: no blur behind it [NV: DeferredLightingCombine.hlsl:81-91].
  if (RtFilteredSky((uint)floor(material * 255.f + 0.5f), pass_flags)) return RT_BLUR_CENTRE;
  if ((rt_reflection_flags.y & 1u) == 0u || RtWholeBarred(pass_flags)) return RT_BLUR_GAME;
  if (water) {
    const uint2 waves = RtRiverWaves(render_pixel);
    if (waves.x != 0u && FlatWaves(UnpackWaterLobe(waves))) return RT_BLUR_NONE;
    return RT_BLUR_LIT;
  }
  // No roughness to give: with flags.y set the mark alone decides.
  return RtTracedHere(render_pixel, 0.f) ? RT_BLUR_NONE : RT_BLUR_GAME;
}

// The second blur's light at a pixel of water: `blurred`, or on a river under Far Water From Waves that much of it as two of the pixel's waves are
// alike, by the game's own measure of two taps (their normals' dot from `min_normal_dot` to 1); the rest is the rays' own light. Near by a pixel
// holds one wave: the game's look, which blurs the thin dark rings a mirrored bank makes where a wave's ray passes the horizon and is folded up
// again (the game's own way, and NVIDIA's: her Godot fork's brdf_inc.glsl:1036 mirrorDirectionAcrossPlane). Far away the waves in one pixel are
// less alike than any two taps the game would mix, and NVIDIA's reflections have no blur [RTXPT RTReflections.hlsl:13-14]. The same share keeps the
// game's highlight of the sun near by (water_effects.hpp PatchWaterWidths).
// The mean dot is 1 - |spread|^2: two slopes of a pixel are sqrt(2) deviations apart along each axis (it is the squared length of their mean
// normal, NVIDIA's measure of how unlike the normals of a texel are: Toksvig, "Mipmapping Normal Maps")
// [OURS OP-438: the game's blur has no form in NVIDIA's water, whose near waves are bare mirrors].
float3 RtRiverLight(float2 render_pixel, float3 blurred, float min_normal_dot) {
  const uint2 waves = RtRiverWaves(render_pixel);
  if (waves.x == 0u) return blurred;
  const float3 spread = UnpackWaterLobe(waves).spread;
  return lerp(t_rt_reflection.Load(int3(render_pixel, 0)).rgb, blurred, smoothstep(min_normal_dot, 1.f, 1.f - dot(spread, spread)));
}

// A tap of water with the game's own reflection, beside whole ray-traced ones: 0, 0, 0 in the reflections is no dark
// reflection there but none at all (a pixel whose weight was too low for a ray, the sky), and would draw a dark line along the
// shore. `light`, the sampler's read, becomes the mean of the lit texels under it (its linear weights), `lit` their share.
// Without an empty texel both stay as they are.
void RtLitTap(Texture2D<float4> reflections, float2 uv, inout float3 light, inout float lit) {
  uint width, height;
  reflections.GetDimensions(width, height);
  const float2 size = float2(width, height);
  const float2 position = uv * size - 0.5f;
  const float2 corner = floor(position);
  float4 sum = 0.f;
  bool empty = false;
  [unroll]
  for (uint index = 0u; index < 4u; ++index) {
    const float2 offset = float2(index & 1u, index >> 1u);
    const float3 texel = reflections.Load(int3(clamp(corner + offset, 0.f, size - 1.f), 0)).rgb;
    const float2 share = 1.f - abs(position - (corner + offset));
    if (any(texel != 0.f)) {
      sum += float4(texel, 1.f) * (share.x * share.y);
    } else {
      empty = true;
    }
  }
  if (empty) {
    light = sum.rgb / max(sum.w, 1e-20f);
    lit = sum.w;
  }
}
#endif

#endif  // SRC_GAMES_TWATTILA_RT_REFLECTION_BLUR_HLSLI_
