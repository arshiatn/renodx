/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What AMD FSR Ray Regeneration's passes of ours share (rt_rrg_pack.hlsl, rt_rrg_finish.hlsl, rt_rrg_check.hlsl; R-2413).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RRG_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RRG_HLSLI_

#include "./rt_rrg_constants.h"

// A light a half float holds: from 0 to its largest, 0 for one that is not finite (one such value would stay in the
// denoiser's history).
float3 HeldLight(float3 light) { return all(isfinite(light)) ? clamp(light, 0.f, RRG_FAR) : 0.f; }

#if defined(RRG_TRACE)
bool RrgSurface(int2 pixel);  // the pack knows a surface by the positions, the finish by the packed depth

// A sun ray's kind, from its lit share and its blocker's distance (rt_sun_pixel.hlsli): without a distance it met nothing
// solid, and a share below 1 is the smoke's on its way.
bool SunRayOpen(float2 ray) { return ray.x > 0.f && !(ray.y > 0.f); }

// The share of the sun the smoke lets through at a pixel: the open rays' mean in the 3 x 3 pixels around it (1: none open).
// [OURS: AMD's sun signal is one distance, with no place for a share (denoising.md 2.5.8). So the denoiser gets a smoky ray
// as an open one and the finish multiplies its result by this. A blocked ray knows no smoke: hence the neighbours. The pack
// takes the same share out of a ray that met leaves in smoke, or the smoke counted twice there.]
float SmokeShare(Texture2D<float2> sun_rays, int2 pixel) {
  float shares = 0.f;
  float open_rays = 0.f;
  [unroll]
  for (int y = -1; y <= 1; ++y) {
    [unroll]
    for (int x = -1; x <= 1; ++x) {
      const int2 near = pixel + int2(x, y);
      if (any(near < 0) || any(near >= int2(rrg.size)) || !RrgSurface(near)) continue;
      const float2 ray = sun_rays[near];
      if (!all(isfinite(ray)) || !SunRayOpen(ray)) continue;
      shares += min(ray.x, 1.f);
      open_rays += 1.f;
    }
  }
  return (open_rays > 0.f) ? (shares / open_rays) : 1.f;
}
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RRG_HLSLI_
