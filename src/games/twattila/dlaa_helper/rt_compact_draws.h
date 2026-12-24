/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The compact draws' table (rt_d3d12.hpp writes it, rt_compact.cs_6_5.hlsl `draws` has its words).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_COMPACT_DRAWS_H_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_COMPACT_DRAWS_H_

#if defined(__cplusplus)
#include <cstdint>

namespace twattila::dlaa_helper {
inline constexpr uint32_t RT_DRAW_ROWS = 5;  // 16 bytes each, a draw's
}  // namespace twattila::dlaa_helper
#else
static const uint RT_DRAW_ROWS = 5u;
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_COMPACT_DRAWS_H_
