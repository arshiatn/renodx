/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// SHaRC Radiance Cache's update: one path (rt_sharc_update.hlsli) from one render pixel of each block of sharc_grid. It runs once the sun's light is known (light_kept[1]: with the game's sun light the learned shade
// light_kept[0] is never solved).
// Builds (build.ps1, with NVIDIA's SHaRC 1.8.3 headers): cs_6_9 with OPACITY_MICROMAPS (_omm) and cs_6_6 without, at
// SHARC_PROPAGATION_DEPTH 2, SHaRC's default and RTX Remix's, and 3 with SHARC_RESAMPLING_DEPTH_MIN 2, RTXPT's pair (_d3r2:
// Radiance Cache Depth 3). Their twins with -D PATH_REGIR (_regir) take a torch from all the scene's, as the paths do;
// without the twin's PSO the plain update runs and picks from the first 32 (rt_d3d12.hpp's fallback). The _ser builds: lib_6_9 with
// PATH_REORDER, a ray generation shader over the blocks [NV: RTXPT Rtxpt/Sharc/SharcIntegration.cpp:345-346, :447-455].
#include "./rt_path.hlsli"
#include "./rt_sharc_update.hlsli"

#if defined(PATH_REORDER)
#if SHARC_ENABLE_RESPONSIVE_LIGHTING
#error SharcGetResponsiveIndexOffset reads a key back that this path wrote before the sort: mark the keys reordercoherent first (hlsl-specs 0027)
#endif
[shader("raygeneration")]
void SortedRayGen() {
  const uint2 cell = DispatchRaysIndex().xy;
#else
[numthreads(8, 8, 1)]
void main(uint3 cell : SV_DispatchThreadID) {
#endif
  const uint2 pixel = SharcUpdatePixel(cell.xy);
  fade_pixel = pixel;  // the first ray's: RTX Remix's start comes out of its G-buffer pass [NV: dxvk-remix a437ee8 gbuffer.slang:72-83]
  if (any(pixel >= uint2(width, height)) || light_kept[1].w <= 0.f) return;
  CacheUpdatePath(pixel, cell.xy, uint3(pixel, frame), view_projection, Camera(), true);
}
