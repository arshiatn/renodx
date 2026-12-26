/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// SHaRC Radiance Cache's update: one path (rt_sharc_update.hlsli) from one render pixel of each sharc_downscale x
// sharc_downscale block. It runs once the sun's light is known (light_kept[1]: with the game's sun light the learned shade
// light_kept[0] is never solved).
// Builds (build.ps1, with NVIDIA's SHaRC 1.8.3 headers): cs_6_9 with OPACITY_MICROMAPS (_omm) and cs_6_6 without, at
// SHARC_PROPAGATION_DEPTH 2, SHaRC's default and RTX Remix's, and 3 with SHARC_RESAMPLING_DEPTH_MIN 2, RTXPT's pair (_d3r2:
// Radiance Cache Depth 3). Their twins with -D PATH_REGIR (_regir) take a torch from all the scene's, as the paths do;
// without the twin's PSO the plain update runs and picks from the first 32 (rt_d3d12.hpp's fallback).
// Its sun and torch rays test leaves and cloth exactly, as RTXPT's training does [NV: RTXPT PathTracerBridgeDonut.hlsli:119-143,
// SharcIntegration.cpp:347-348]; its paths' own rays pass them by where micromaps are (TRACE_SURFACE). Two cheaper forms, tests only
// (RENODX_TW_CONTROL_DEFINES) [NV: Whitepapers, pt_performance_whitepaper]: LAB_SHARC_SHADOW_2_STATE, no unknown micromap states
// (section 3); LAB_SHARC_SHADOW_OPAQUE, a leaf's whole card blocks (section 14; it prefers micromaps to this).
#include "./rt_path.hlsli"
#include "./rt_sharc_update.hlsli"

[numthreads(8, 8, 1)]
void main(uint3 cell : SV_DispatchThreadID) {
  const uint2 pixel = SharcUpdatePixel(cell.xy);
  if (any(pixel >= uint2(width, height)) || light_kept[1].w <= 0.f) return;
#if defined(LAB_SHARC_SHADOW_OPAQUE)
  scene_ray_flags = RAY_FLAG_FORCE_OPAQUE;
#elif defined(LAB_SHARC_SHADOW_2_STATE) && defined(OPACITY_MICROMAPS)
  scene_ray_flags = RAY_FLAG_FORCE_OMM_2_STATE;
#endif
  CacheUpdatePath(pixel, uint3(pixel, frame), view_projection, Camera(), true);
}
