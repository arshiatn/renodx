/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * HDR colour against the game's SDR picture, for the tone mapper tests: linear BT.709, white 1, `width` columns a row, the
 * light rising row by row. `ok_lab`: the test's own OkLab.
 */

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <vector>

namespace tw_test {

// Sky blue: blue the largest channel, red the smallest.
constexpr std::array<std::array<float, 3>, 8> SKY_COLOURS = {{{0.2f, 0.45f, 1.f}, {0.35f, 0.45f, 1.f}, {0.2f, 0.55f, 1.f}, {0.35f, 0.55f, 1.f},
                                                              {0.2f, 0.65f, 1.f}, {0.35f, 0.65f, 1.f}, {0.2f, 0.75f, 1.f}, {0.35f, 0.75f, 1.f}}};

// The mean OkLab hue difference (degrees) of SKY_COLOURS, which stand from `first_column` on, where SDR's brightest channel is
// 0.8 or more and both chromas are 0.04 or more.
template <typename OkLab>
float SkyHueError(const std::vector<std::array<float, 3>>& sdr, const std::vector<std::array<float, 3>>& hdr, size_t width, size_t first_column,
                  const OkLab& ok_lab) {
  float sum = 0.f;
  size_t count = 0;
  for (size_t row = 0; row < sdr.size(); row += width) {
    for (size_t i = row + first_column; i < row + first_column + SKY_COLOURS.size(); ++i) {
      const auto game = ok_lab(sdr[i]);
      const auto ours = ok_lab(hdr[i]);
      if (*std::max_element(sdr[i].begin(), sdr[i].end()) < 0.8f || std::hypot(game[1], game[2]) < 0.04f || std::hypot(ours[1], ours[2]) < 0.04f) continue;
      sum += std::abs(std::remainder(std::atan2(ours[2], ours[1]) - std::atan2(game[2], game[1]), 2.f * std::numbers::pi_v<float>));
      ++count;
    }
  }
  if (count == 0) return std::numeric_limits<float>::infinity();
  return sum / static_cast<float>(count) * 180.f / std::numbers::pi_v<float>;
}

// How far a pale colour turns grey and back as the light rises: the largest fall of its OkLab chroma under its highest so far
// where SDR shows 15 to 150 nits (white 203). The pale colours: every third column from 1 (21 hues at saturation 0.4).
template <typename OkLab>
float PaleColourFall(const std::vector<std::array<float, 3>>& sdr, const std::vector<std::array<float, 3>>& hdr, size_t width, const OkLab& ok_lab) {
  float worst = 0.f;
  for (size_t column = 1; column < width; column += 3) {
    float highest = 0.f;
    for (size_t i = column; i < sdr.size(); i += width) {
      const float sdr_nits = 203.f * (0.2126390059f * sdr[i][0] + 0.7151686788f * sdr[i][1] + 0.0721923154f * sdr[i][2]);
      if (sdr_nits < 15.f || sdr_nits > 150.f) continue;
      const auto lab = ok_lab(hdr[i]);
      const float chroma = std::hypot(lab[1], lab[2]);
      highest = std::max(highest, chroma);
      worst = std::max(worst, highest - chroma);
    }
  }
  return worst;
}

}  // namespace tw_test
