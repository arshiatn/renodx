/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_SSR_MARCH_HLSLI_
#define SRC_GAMES_TWATTILA_SSR_MARCH_HLSLI_

// The screen-space reflections' hierarchical march: FidelityFX SSSR's traversal (ffx_sssr/ffx_sssr.h, MIT, Copyright
// (c) 2021 Advanced Micro Devices) over the depth's min pyramid (t10, built before the draw by ssr_hiz.hpp), its hit
// refined and checked. The includer defines FFX_SSSR_LoadWorldSpaceNormal and FFX_SSSR_ScreenSpaceToViewSpace (in its
// own space: Attila's view space, Rome II's water world space) and SI (ssr_hierarchical, units_per_metre) first, and SSR_VIEW_SIZE (the
// view's size in pixels: DLSS below 100% draws it into the top-left of the screen-size textures) where it knows it;
// else the pyramid's size is the view's.
Texture2D<float> t_ssr_hiz : register(t10);

// A level's texel; one past its last row or column (FidelityFX halves the size without rounding down) is the last.
// The level's size from level 0's by D3D's mip rule (max(size >> level, 1)): the same for every level the pyramid has
// (a load past its last level reads 0 either way), and the march's loop no longer asks for it every step.
float FFX_SSSR_LoadDepth(int2 pixel, int mip)
{
  uint width, height, levels;
  t_ssr_hiz.GetDimensions(0, width, height, levels);
  const int2 size = int2(max(uint2(width, height) >> mip, 1u));
  if (all(pixel <= size)) pixel = min(pixel, size - 1);
  return t_ssr_hiz.Load(int3(pixel, mip));
}

#define FFX_SSSR_NO_WAVE_OPS
#include "./ffx_sssr/ffx_sssr.h"

// The thickness a hit may lie behind the surface it lands on (FFX_SSSR_ValidateHit's depth_buffer_thickness), from the
// hit's distance from the camera and `ray_step` (how far the ray's distance from the camera grows over the pixel
// diagonal before its hit: about 1.41 texels on axis-aligned rays). [OURS: 0.25 m + 2 % of the hit's distance; AMD
// keeps a constant (ffx_sssr.h "Add constant in linear space ..."); R-690's G1 sweep (test/tw_sssr_hits) measures it
// against other forms.] The metres x the world's units a metre [NV: RTX Remix particle_system_evolve.comp.slang:96,
// collisionThickness x sceneScale]; the 2 % is a share. NVIDIA Research's form is a constant (Deep G-Buffers 2016, 3.6:
// 0.5 m); NVIDIA's sample (RTXPT IntroSample SSRPasses.hlsl, SSRCS) fades over 2 % of the depth, without a constant, against the
// hit's own texel; Unity HDRP's default is 1 % of the depth: on the own texel (tw_sssr_hits' T7 D0) better than ours (R-2815). The
// share stands first: a battle's rounding stays the one it had without the scale. Test builds define their own; the
// default ignores `ray_step`.
#ifndef SSR_HIT_THICKNESS
#define SSR_HIT_THICKNESS(hit_distance, ray_step) (0.02f * (hit_distance) + 0.25f * SI.units_per_metre)
#endif

// The pyramid is there (built this frame) and the setting is on.
bool SsrHierarchicalReady()
{
  uint width, height, levels;
  t_ssr_hiz.GetDimensions(0, width, height, levels);
  return SI.ssr_hierarchical != 0.f && width != 0;
}

// A ray from `origin` (screen: uv, depth 0 near) along `direction` (its end minus `origin`, in screen space;
// `direction_world` the same for FidelityFX's back-face check), at most `max_steps`: its hit (refined: where, between a
// texel before it and it, the ray first goes behind the full-resolution depth, 4 halvings: contact edges in place to a
// fraction of a texel) and the confidence (FidelityFX's checks: on screen, not the sky, not a back face, within a
// thickness of the surface of a quarter metre (in the world's units) plus 2% of its distance from `camera` (the includer's space)); 0: none.
float SsrTrace(float3 origin, float3 direction, float3 direction_world, uint max_steps, float3 camera, out float3 hit)
{
#ifdef SSR_VIEW_SIZE
  const float2 screen_size = SSR_VIEW_SIZE;
#else
  uint width, height, levels;
  t_ssr_hiz.GetDimensions(0, width, height, levels);
  const float2 screen_size = float2(width, height);
#endif
  bool valid_hit;
  hit = FFX_SSSR_HierarchicalRaymarch(origin, direction, true, screen_size, 0, 0, max_steps, valid_hit);
  [branch]
  if (!valid_hit) return 0.f;
  const float along = dot(hit.xy - origin.xy, direction.xy) / max(dot(direction.xy, direction.xy), 1e-12f);
  const float texel = length(1.f / screen_size) / max(length(direction.xy), 1e-6f);
  float before = max(along - texel, 0.f);
  float after = along;
  // SSR_NO_REFINEMENT (test only, R-690's G2): no halvings, the hit at `along` with today's rounding.
#ifndef SSR_NO_REFINEMENT
  [unroll]
  for (int halving = 0; halving < 4; ++halving)
  {
    const float middle = 0.5f * (before + after);
    const float3 sample_position = origin + direction * middle;
    const bool behind = sample_position.z >= FFX_SSSR_LoadDepth(int2(sample_position.xy * screen_size), 0);
    after = behind ? middle : after;
    before = behind ? before : middle;
  }
#endif
  hit = origin + direction * after;
#ifdef SSR_HIT_CONFIDENCE
  // Test only (test/tw_sssr_hits, R-2800): the hit's confidence by another rule than a thickness.
  return SSR_HIT_CONFIDENCE(hit, origin, direction, direction_world, along, screen_size);
#else
  return FFX_SSSR_ValidateHit(
      hit, origin.xy, direction_world, screen_size,
      SSR_HIT_THICKNESS(
          length(FFX_SSSR_ScreenSpaceToViewSpace(hit) - camera),
          abs(length(FFX_SSSR_ScreenSpaceToViewSpace(hit) - camera)
              - length(FFX_SSSR_ScreenSpaceToViewSpace(origin + direction * max(along - texel, 0.f)) - camera))));
#endif
}

#endif  // SRC_GAMES_TWATTILA_SSR_MARCH_HLSLI_
