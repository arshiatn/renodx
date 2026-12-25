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
RT_DRAW_NUMBER RT_DRAW_ROWS = 5u;
// A draw's row of its clusters' places, one from templates only: the GPU address of its first instance's first cluster (low, high), its
// set's blocks of 128 bytes an instance, its set's first asking template beside its own (0xFFFFFFFF: none).
RT_DRAW_NUMBER RT_DRAW_PLACE = 4u;
// The clusters the instantiated run has room for: the places stand behind so many arguments of 32 bytes.
RT_DRAW_NUMBER RT_DRAW_HEAD = RT_DRAW_ROOM * RT_DRAW_ROWS;
RT_DRAW_NUMBER RT_DRAW_HEAD_ROWS = 1u;

#undef RT_DRAW_NUMBER
#if defined(__cplusplus)
}  // namespace twattila::dlaa_helper
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_COMPACT_DRAWS_H_
