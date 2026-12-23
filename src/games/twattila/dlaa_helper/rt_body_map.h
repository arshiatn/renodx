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
// Where this scene has the add-on's things, by the add-on's own numbers, this frame's and last frame's in turn (`list` 0 or 1;
// BODY_NONE: not in the scene). A soldier: {his first cluster, his cluster set's number}. A rigid thing: its place in the TLAS, with
// BODY_RIGID_NEW where its mesh was built for this scene (its triangles are not last frame's).
RT_BODY_NUMBER BODY_SOLDIER_ROOM = 1u << 18;
RT_BODY_NUMBER BODY_RIGID_ROOM = 1u << 17;
RT_BODY_NUMBER BODY_RIGID_NEW = 0x80000000u;
RT_BODY_NUMBER BODY_MAP_SOLDIERS = BODY_MAP_CLUSTERS + BODY_MAP_CLUSTER_ROOM * BODY_PAIR_BYTES;
RT_BODY_NUMBER BODY_MAP_RIGID = BODY_MAP_SOLDIERS + 2u * BODY_SOLDIER_ROOM * 8u;
RT_BODY_NUMBER BODY_MAP_PLACED = BODY_MAP_RIGID + 2u * BODY_RIGID_ROOM * 4u;

// The add-on's answers (dlaa_bridge.h rt_bodies_texture), a record a texel, BODY_ANSWERS_WIDTH a row: from row 0 on the soldiers' last
// records by this frame's (soldier_past.cs_5_0.hlsl soldier_pasts: the record + 1; 0 or the top bit: none), from
// BODY_ANSWERS_RIGID_ROW on the rigid things of this frame by last frame's record (motion_past.cs_5_0.hlsl motion_claims: the
// record in the low 17 bits; 0xFFFFFFFF: nobody).
RT_BODY_NUMBER BODY_ANSWERS_WIDTH = 1024u;
RT_BODY_NUMBER BODY_ANSWERS_RIGID_ROW = BODY_SOLDIER_ROOM / BODY_ANSWERS_WIDTH;
RT_BODY_NUMBER BODY_ANSWERS_HEIGHT = BODY_ANSWERS_RIGID_ROW + BODY_RIGID_ROOM / BODY_ANSWERS_WIDTH;

// rt_body_links.hlsl's passes.
RT_BODY_NUMBER BODY_PASS_CLEAR = 0u;
RT_BODY_NUMBER BODY_PASS_UNLINK = 1u;
RT_BODY_NUMBER BODY_PASS_LINK = 2u;
RT_BODY_NUMBER BODY_PASS_CLOTH = 3u;

#undef RT_BODY_NUMBER
#if defined(__cplusplus)
}  // namespace twattila::dlaa_helper
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_BODY_MAP_H_
