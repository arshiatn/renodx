/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Which body of last frame's ray scene is which of this one's (R-2735): the layout of the raw buffer `body_map`, one for the
// shaders (rt_body_place.hlsli) and what writes it. A table last -> this for every surface, standing or moving, "none" where it is
// gone: RTX Remix's (dxvk-remix rtx_accel_manager.cpp:2236-2297).
// A body's number: its instance's place in the TLAS, or BODY_CLUSTER + its compact cluster's number in this scene.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_BODY_MAP_H_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_BODY_MAP_H_

#if defined(__cplusplus)
#include <cstdint>

namespace twattila::dlaa_helper {
#define RT_BODY_NUMBER inline constexpr uint32_t
#else
#define RT_BODY_NUMBER static const uint
#endif

RT_BODY_NUMBER BODY_CLUSTER = 0x80000000u;
RT_BODY_NUMBER BODY_NONE = 0xFFFFFFFFu;   // not in the other frame: gone, or new
RT_BODY_NUMBER BODY_STILL = 0xFFFFFFFEu;  // in this -> last: a thing without a number, its points keep their place in the world

// The header's words, as bytes.
RT_BODY_NUMBER BODY_MAP_FIRST_CLUSTER_RECORD = 0u;  // the record of this scene's compact cluster 0 (0xFFFFFFFF: none)
RT_BODY_NUMBER BODY_MAP_FIRST_PLACED = 4u;          // the first placed instance's place in the TLAS (0xFFFFFFFF: none)
RT_BODY_NUMBER BODY_MAP_PLACED_LAST = 8u;           // which of `scene_instances` was written last: this frame's
RT_BODY_NUMBER BODY_MAP_SCENE = 12u;                // the scene's number
RT_BODY_NUMBER BODY_MAP_FIRST_CLUSTER_RECORD_LAST = 16u;  // word 0 of last frame's scene, for its records
RT_BODY_NUMBER BODY_MAP_HEADER_BYTES = 256u;

// A pair a number: {last frame's -> this frame's, this frame's -> last frame's}. The placed ones at the end: their room grows.
RT_BODY_NUMBER BODY_PAIR_BYTES = 8u;
RT_BODY_NUMBER BODY_MAP_CLUSTERS = BODY_MAP_HEADER_BYTES;
RT_BODY_NUMBER BODY_MAP_CLUSTER_ROOM = 1u << 20;  // dlaa_bridge.h RT_DYNAMIC_CLUSTERS
RT_BODY_NUMBER BODY_MAP_PLACED = BODY_MAP_CLUSTERS + BODY_MAP_CLUSTER_ROOM * BODY_PAIR_BYTES;

#undef RT_BODY_NUMBER
#if defined(__cplusplus)
}  // namespace twattila::dlaa_helper
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_BODY_MAP_H_
