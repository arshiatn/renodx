/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// PathConstants::sharc_flags' bits, the one list the shaders and rt_d3d12.hpp include (C++: twattila::dlaa_helper's
// constants). 0 is RTX Remix's set, the default; each bit is another NVIDIA program's form (Radiance Cache Form; tests: RENODX_TW_SHARC_NUMBERS).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_BITS_H_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_BITS_H_

#if defined(__cplusplus)
#include <cstdint>

namespace twattila::dlaa_helper {
#define RT_SHARC_BIT inline constexpr uint32_t
#else
#define RT_SHARC_BIT static const uint
#endif
// The start pixel: a random one of each block [NV: SHARC docs\Integration.md:98; RTXPT Rtxpt\Sharc\SharcIntegration.cpp:338-339].
RT_SHARC_BIT SHARC_RANDOM_PIXEL = 1u;
// One last ray after the last stored hit: a miss brings the sky, a hit nothing [NV: RTXPT PathTracerHandleHit.hlsli:409-414,
// :485-493].
RT_SHARC_BIT SHARC_LAST_RAY = 2u;
// A voxel holds all light leaving its surface, the hit's own too [NV: SHARC AGENTS.md:545; RTXPT PathTracerSHaRC.hlsli:217-253].
RT_SHARC_BIT SHARC_WHOLE_LIGHT = 4u;
// The surface's colour taken out of the voxel's light [NV: RTXPT Rtxpt\Sharc\SharcIntegration.h:37].
RT_SHARC_BIT SHARC_DEMODULATED = 8u;
// The paths take the screen's light first at every hit the screen shows [OURS: a test arm; NVIDIA's programs ask the cache first with
// Ray Reconstruction].
RT_SHARC_BIT SHARC_SCREEN_FIRST = 16u;
// Every leaf in a voxel under one normal, whichever way it faces: one entry for all of them (Leaves Share Cells) [NV: NRD-Sample a4f1be9
// Shaders\Shared.hlsli:23 USE_SHARC_THIN_NORMAL_MERGING, RaytracingShared.hlsli:429]. A row's too, not the tests' alone.
RT_SHARC_BIT SHARC_LEAVES_ONE_CELL = 32u;
// From this bit on, three bits: the picture rt_sharc_view.hlsl makes, by NVIDIA's own debug functions (0: none). The add-on's Ray Tracing
// Debug View has them from "Light Cache Cells" on, in this order.
RT_SHARC_BIT SHARC_VIEW_SHIFT = 8u;
RT_SHARC_BIT SHARC_VIEW_CELLS = 1u;    // each cell in a colour of its own
RT_SHARC_BIT SHARC_VIEW_PLACES = 2u;   // the cache's places from its first on: filled green (or orange), empty black
RT_SHARC_BIT SHARC_VIEW_SEARCHES = 3u;  // how many places a cell's search went on: blue none, then green, yellow, red five or more; not there: yellow at the least
RT_SHARC_BIT SHARC_VIEW_HEAT = 4u;     // the Light Bounce's rays: green one, red two or more
RT_SHARC_BIT SHARC_VIEW_LIGHT = 5u;    // the light a cell holds
#undef RT_SHARC_BIT
// One dispatch for the update's paths and the paths that read the cache: the update's threads lie row by row in front of the paths' texels,
// `row_width` in a row, in whole rows of 8, so that no thread group has both kinds [NV: dxvk-remix a437ee8
// rtx_spatially_hashed_radiance_cache.cpp:250-255].
#if defined(__cplusplus)
constexpr uint32_t SharcUpdateRows(uint32_t blocks, uint32_t row_width) {
#else
uint SharcUpdateRows(uint blocks, uint row_width) {
#endif
  return ((blocks + row_width - 1u) / row_width + 7u) & ~7u;
}
#if defined(__cplusplus)
}  // namespace twattila::dlaa_helper
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_BITS_H_
