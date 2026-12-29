/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The compact draws' table (rt_compact.cs_6_5.hlsl's `draws`, written by rt_d3d12.hpp's Record): rows of 16 bytes, RT_DRAW_ROWS a draw,
// then behind the last possible draw the rows for all of them.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_COMPACT_DRAWS_H_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_COMPACT_DRAWS_H_

#if defined(__cplusplus)
#include <cstdint>

namespace twattila::dlaa_helper {
#define RT_DRAW_NUMBER inline constexpr uint32_t
#else
#define RT_DRAW_NUMBER static const uint
#endif

RT_DRAW_NUMBER RT_DRAW_ROOM = 16384u;  // dlaa_bridge.h RT_COMPACT_DRAWS
RT_DRAW_NUMBER RT_DRAW_ROWS = 7u;
// A draw's row of its clusters' places, one from templates only: the GPU address of its first instance's first cluster (low, high), its
// set's blocks of 128 bytes an instance, its set's first asking template beside its own (0xFFFFFFFF: none).
RT_DRAW_NUMBER RT_DRAW_PLACE = 4u;
// Its micromaps, one from templates built with them: the GPU address of their array (low, high; 0: none), of the index (4 bytes) of its
// first cluster's first triangle.
RT_DRAW_NUMBER RT_DRAW_MICROMAPS = 5u;
// The GPU address of its first instance's first vertex (low, high), its first soldier's number, 0.
RT_DRAW_NUMBER RT_DRAW_BLOCK = 6u;
// With a draw's rows' texel: they lie in the helper's own piece (an add-on that streams into the shared texture), not in the rows' buffer.
RT_DRAW_NUMBER RT_ROWS_IN_PIECE = 1u << 31u;
// The clusters each run has room for (the places stand behind so many arguments of 32 bytes), the clusters with a garbage triangle that
// can be repaired, a repaired one's bytes; the GPU addresses of the arguments and of the set's clas; of a block of zeros; then four zeros, the
// repairs' count at its start.
RT_DRAW_NUMBER RT_DRAW_HEAD = RT_DRAW_ROOM * RT_DRAW_ROWS;
RT_DRAW_NUMBER RT_DRAW_HEAD_ROWS = 4u;

// Bytes of a cluster in the arguments' buffer (rt_cluster_places.hpp ArgumentsLayout), and of a repaired one's place, NVAPI's
// TRIANGLE_CLUSTER_ARGS, list (three bytes a triangle) and corners (16 bytes each), each in a run of its own behind their count.
RT_DRAW_NUMBER RT_CLUSTER_ARGS_BYTES = 104u;
RT_DRAW_NUMBER RT_REPAIR_COUNT_BYTES = 16u;
RT_DRAW_NUMBER RT_REPAIR_PLACE_BYTES = 8u;
RT_DRAW_NUMBER RT_REPAIR_ARGS_BYTES = 64u;
RT_DRAW_NUMBER RT_REPAIR_LIST_BYTES = 384u;
RT_DRAW_NUMBER RT_REPAIR_CORNERS_BYTES = 4096u;

#undef RT_DRAW_NUMBER
#if defined(__cplusplus)
}  // namespace twattila::dlaa_helper
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_COMPACT_DRAWS_H_
