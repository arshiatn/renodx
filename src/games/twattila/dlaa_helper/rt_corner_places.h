/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Where a triangle's three corners are read again after the builds (R-1980): the numbers rt_scene.hlsli TriangleCorners reads with and
// rt_d3d12.hpp, rt_scene_data.hlsli and rt_compact.cs_6_5.hlsl write with. A still mesh's stand in position_pool, 36 bytes a triangle at
// its number (its record's first triangle's plus its own); anything else's are the scene's own vertices, found through its record's place behind them.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_CORNER_PLACES_H_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_CORNER_PLACES_H_

#if defined(__cplusplus)
#include <cstdint>

namespace twattila::dlaa_helper {
#define RT_CORNER_NUMBER inline constexpr uint32_t
#else
#define RT_CORNER_NUMBER static const uint
#endif

// A triangle's number under it is a still mesh's: 8 M for buildings, trees and the like, and a whole battle's ground out of view (4.3 M at most).
RT_CORNER_NUMBER CORNER_STATIC_TRIANGLES = 13u << 20;
// In position_pool, 8 bytes a record: its first vertex, and the byte in the cluster sets where its first triangle's three vertices begin
// (a byte each, vertices of the cluster).
RT_CORNER_NUMBER CORNER_PLACES_OFFSET = CORNER_STATIC_TRIANGLES * 36u;
RT_CORNER_NUMBER CORNERS_IN_ORDER = 0xFFFFFFFFu;  // no such bytes: three vertices a triangle, one after the other
RT_CORNER_NUMBER CORNERS_IN_ORDER_CUT = 0xFFFFFFFEu;  // the same in a cluster; under it: the bytes, always a cluster's
// The low bits of a corner's x, y and z that a cluster is built without, templates and clusters from triangles alike: less memory [NV:
// vk_animated_clusters 497b6d0 README.md:53, "highly recommended, especially cluster templates"; the number: dx12_forest_ray_tracing
// 86e32b7 terrain_dx12.hpp:80; a corner moves by 3 float steps an axis at most, a ray starts 4 off (LeavingOrigin)]. Whoever reads such a
// corner again cuts it too (rt_scene.hlsli TriangleCorners).
#if defined(TEST_CLUSTER_POSITION_BITS)
RT_CORNER_NUMBER CLUSTER_POSITION_BITS = TEST_CLUSTER_POSITION_BITS;  // tests only
#else
RT_CORNER_NUMBER CLUSTER_POSITION_BITS = 2u;
#endif
// A severed corner's UV (dlaa_bridge.h RT_SEVERED, alpha-tested parts): rt_capture.hlsli RtHalfBits writes 0x7C00 for a UV that is no
// number, never this; as one number it is finite.
RT_CORNER_NUMBER RT_SEVERED_UV = 0x7C017C01u;
// A vertex's place: its piece << CORNER_PIECE_SHIFT + its number there. Pieces 0 and 1 are the helper's own, one a scene in turn while ReSTIR PT
// asks last frame's (rt_d3d12.hpp OwnPiece; else 1 is empty), then the game's (dlaa_bridge.h RtPiece), then the see-through layers' (rt_layer_scene.hpp).
// A draw never crosses two pieces, so its first vertex's place plus a number is the place of another of its own.
RT_CORNER_NUMBER CORNER_PIECES = 34u;
RT_CORNER_NUMBER CORNER_STREAMED_PIECE = 2u;
RT_CORNER_NUMBER CORNER_LAYERS_PIECE = CORNER_PIECES - 1u;
RT_CORNER_NUMBER CORNER_PIECE_SHIFT = 26u;
RT_CORNER_NUMBER CORNER_IN_PIECE = (1u << 26u) - 1u;

#undef RT_CORNER_NUMBER
#if defined(__cplusplus)
}  // namespace twattila::dlaa_helper
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_CORNER_PLACES_H_
