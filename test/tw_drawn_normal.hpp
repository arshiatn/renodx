/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * A drawn triangle's normal as the add-on hands it to the helper (rt_geo_normal, src/games/twattila/rt_positions.cs_5_0.hlsl): an octahedron
 * of 16 bits a part, 0 to 65534 [NV: Donut (MIT) include/donut/shaders/utils.hlsli:80-119], the plant's bit in the lowest of the upper half.
 */

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace tw_test {

// As the draws write it.
inline uint32_t PackedNormal(const std::array<double, 3>& n) {
  const double sum = std::abs(n[0]) + std::abs(n[1]) + std::abs(n[2]);
  double x = n[0] / sum;
  double y = n[1] / sum;
  if (n[2] < 0.0) {
    const double folded = (1.0 - std::abs(y)) * (x >= 0.0 ? 1.0 : -1.0);
    y = (1.0 - std::abs(x)) * (y >= 0.0 ? 1.0 : -1.0);
    x = folded;
  }
  const auto half = [](double value) { return static_cast<uint32_t>(std::lround(std::clamp((value * 0.5) + 0.5, 0.0, 1.0) * 65534.0)); };
  return half(x) | (half(y) << 16);
}

// As rt_positions hands it on.
inline uint32_t DrawnNormal(const std::array<double, 3>& n, bool plant) {
  const uint32_t packed = PackedNormal(n);
  const uint32_t lower = packed & 0xFFFFu;
  const uint32_t upper = packed >> 16;
  const uint32_t solid = std::max(upper & ~1u, (lower == 0) ? 2u : 0u);
  return lower | ((plant ? (std::min(upper, 0xFFFDu) | 1u) : solid) << 16);
}

}  // namespace tw_test
