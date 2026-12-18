/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// SHaRC Radiance Cache's update (rt_sharc.hlsli: compiled with NVIDIA's SHaRC 1.8.3 headers, not part of this file): a
// thread per cell of the update grid (rt_camera.hlsli sharc_update_width x sharc_update_height: the guide's 5 x 5 blocks,
// or Remix's grid, rt_d3d12.hpp sharc_grid_) traces one path from its texel (rt_sharc_update.hlsli SharcUpdatePath).
// SHaRC carries each voxel's light back to the surface before it (SHARC_PROPAGATION_DEPTH 2, 1.8.3's default with
// resampling: 4 with resampling hung the GPU in the harness, the 5090, when the cache was new every frame; never 4), the
// cache's resampling the bounces past it over frames. Every light handed in through SharcInput (finite, capped). SHaRC
// stops a path whose voxel it cannot insert (a full bucket).
// Build (build.ps1, with SHaRC): dxc -T cs_6_9 -D OPACITY_MICROMAPS -D SHARC -D SHARC_UPDATE=1
// -D SHARC_PROPAGATION_DEPTH=2 -enable-16bit-types -Fh rt_sharc_update.h -Vn RT_SHARC_UPDATE.
// Its twin with -D PATH_REGIR (rt_sharc_update_regir.h, DXR 1.2) takes T2's torch light as the paths do; without the
// twin's PSO this plain update runs and keeps LocalLights' (the first 32 lights) while the paths take T2's (up to 128):
// rt_d3d12.hpp's fallback. Radiance Cache Depth 3 (bridge RT_RESTIR_SHARC_DEPTH_3) builds both at -D SHARC_PROPAGATION_DEPTH=3
// -D SHARC_ENABLE_CACHE_RESAMPLING=1 -D SHARC_RESAMPLING_DEPTH_MIN=2 (rt_sharc_update_d3r2.h, _d3r2_regir.h; RTXPT 1.9.0's pair).
#include "./rt_path.hlsli"
#include "./rt_sharc_update.hlsli"

[numthreads(8, 8, 1)]
void main(uint3 cell : SV_DispatchThreadID) {
  if (cell.x >= sharc_update_width || cell.y >= sharc_update_height) return;
  SharcUpdatePath(SharcUpdateTexel(cell.xy));
}
