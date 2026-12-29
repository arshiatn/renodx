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

// The normal a solid's light stands about over a level triangle (0, 1, 0); `normal`, and `view` toward the eye, of unit length. One sheet seen from behind is turned (rt_nrd_normal.hlsli
// NrdNormal), one still past the triangle lifted onto its side, then it leans toward the triangle's until the eye's mirror stays over it, 0.01 or 0.98 of the eye's own height [NV: RTX
// Remix math.slangh:528-599]. By halving: another way than rt_lobe_normal.hlsli's closed form.
inline std::array<double, 3> SolidNormal(std::array<double, 3> normal, const std::array<double, 3>& view) {
  const auto toward_eye = [&](const std::array<double, 3>& n) { return (n[0] * view[0]) + (n[1] * view[1]) + (n[2] * view[2]); };
  if (normal[1] < -0.5 && toward_eye(normal) < 0.) normal = {-normal[0], -normal[1], -normal[2]};
  if (normal[1] < 0.) normal[1] = 0.001;
  const auto leaned = [&](double share) {
    std::array<double, 3> part = {share * normal[0], 1. + (share * (normal[1] - 1.)), share * normal[2]};
    const double length = std::hypot(part[0], part[1], part[2]);
    for (double& axis : part) axis /= length;
    return part;
  };
  const auto clears = [&](const std::array<double, 3>& n) { return (2. * toward_eye(n) * n[1]) - view[1] >= std::min(0.98 * view[1], 0.01); };
  if (clears(leaned(1.))) return leaned(1.);
  double low = 0.;
  double high = 1.;
  for (int halving = 0; halving < 50; ++halving) {
    const double middle = 0.5 * (low + high);
    (clears(leaned(middle)) ? low : high) = middle;
  }
  return leaned(low);
}

// What an even sky brings about that normal from over the triangle, as a share of the whole.
inline double SolidShare(const std::array<double, 3>& normal, const std::array<double, 3>& view) { return 0.5 * (1. + SolidNormal(normal, view)[1]); }

}  // namespace tw_test
