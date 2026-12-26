/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The upscaling modes' render sizes (talesofarise_dlss/engine_scale.hpp RenderPercentage) with a game's own table of modes
 * (AA_MODES), as Unreal then draws them: ceil(size x percentage / 100) in floats. On the processor alone. Bars:
 *  - with NVIDIA's size (nvidia_render_sizes.tsv: NGX's own answers to its optimal-settings query, DLSS's and Ray
 *    Reconstruction's): the view is that size wherever one percentage gives both sides, else one row or column more; never
 *    less, and inside the range NGX reports [NV: DLSS Programming Guide 3.2.1, 3.2.2];
 *  - without one (FSR, XeSS, Ultra Quality, NGX not asked yet), free window sizes too: the mode's share of each side rounded up,
 *    at most one more; never below it (Performance's range starts at 1/2; XeSS-SR Developer Guide: at most 3.0x);
 *  - none is refused: inside the mode's scales, one scale on both sides (Evaluate's own tests).
 * The controls (N, not here): the share rounded to the nearest, no pixel more where one percentage can not give both sides, a mode
 * that asks for another mode's size.
 */

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <span>
#include <sstream>
#include <string>

#include "../../talesofarise_dlss/engine_scale.hpp"

namespace render_sizes {

struct Mode {
  std::string name;
  float minimum_scale;
  float maximum_scale;
  float percentage;
  uint32_t nvidia_mode;  // dlaa_bridge::RENDER_SIZES_*
};

using Size = std::array<uint32_t, 2>;

// The failures' count.
inline int Run(std::span<const Mode> modes, const std::filesystem::path& nvidia_sizes) {
  int failures = 0;
  uint32_t cells = 0;
  uint32_t exact = 0;
  const auto check = [&](const Size& screen, const Mode& mode, const std::optional<Size>& nvidia, const Size& lowest, const Size& highest) {
    const float percentage = talesofarise::engine_scale::RenderPercentage(screen, mode.percentage / 100.f, nvidia);
    Size view = {};
    std::array<float, 2> scale = {};
    std::string fault;
    for (size_t side = 0; side < 2; ++side) {
      view[side] = static_cast<uint32_t>(std::ceil(static_cast<float>(screen[side]) * (percentage / 100.f)));
      scale[side] = static_cast<float>(view[side]) / static_cast<float>(screen[side]);
      if (view[side] != static_cast<uint32_t>(std::ceil(static_cast<float>(screen[side]) * (percentage * 0.01f)))) {
        fault += " hangs on the float's last bit";
      }
      if (view[side] < lowest[side] || view[side] > highest[side]) {
        fault += " outside NGX's range";
      }
    }
    if (std::ranges::any_of(scale, [&](float share) { return share < mode.minimum_scale || share > mode.maximum_scale; })) {
      fault += " refused";
    }
    if (std::abs(scale[0] - scale[1]) > std::max(2.f / static_cast<float>(screen[0]), 2.f / static_cast<float>(screen[1]))) {
      fault += " two scales";
    }
    Size wanted = {};
    for (size_t side = 0; side < 2; ++side) {
      wanted[side] = (nvidia ? (*nvidia)[side] : static_cast<uint32_t>(std::ceil((static_cast<double>(screen[side]) * mode.percentage / 100) - 0.01)));
    }
    // The shares, times both sides, whose ceil is `wanted`: above the first, up to the second.
    const auto product = [&](uint64_t width, uint64_t height) { return std::array{width * screen[1], height * screen[0]}; };
    const auto above = std::ranges::max(product(wanted[0] - 1, wanted[1] - 1));
    const auto up_to = std::ranges::min(product(wanted[0], wanted[1]));
    // 1/40 of a pixel of the width: floats of 5760 need far less.
    const bool possible = up_to > above && (up_to - above) * 40 >= screen[1];
    const uint32_t more = (view[0] - wanted[0]) + (view[1] - wanted[1]);
    if (view[0] < wanted[0] || view[1] < wanted[1]) {
      fault += " smaller than " + std::to_string(wanted[0]) + "x" + std::to_string(wanted[1]);
    } else if (more > (possible ? 0u : 1u)) {
      fault += " larger than " + std::to_string(wanted[0]) + "x" + std::to_string(wanted[1]);
    }
    ++cells;
    exact += (more == 0 ? 1 : 0);
    if (fault.empty()) return;
    ++failures;
    std::cout << "FAIL " << screen[0] << "x" << screen[1] << " " << mode.name << (nvidia ? " (NVIDIA's)" : "") << ": " << view[0] << "x" << view[1] << fault << "\n";
  };

  std::ifstream file(nvidia_sizes);
  uint32_t rows = 0;
  for (std::string line; std::getline(file, line);) {
    if (line.starts_with('#')) continue;
    std::istringstream row(line);
    std::string feature;
    uint32_t nvidia_mode = 0;
    Size screen = {};
    Size optimal = {};
    Size lowest = {};
    Size highest = {};
    if (!(row >> feature >> screen[0] >> screen[1] >> nvidia_mode >> optimal[0] >> optimal[1] >> lowest[0] >> lowest[1] >> highest[0] >> highest[1])) continue;
    const auto mode = std::ranges::find(modes, nvidia_mode, &Mode::nvidia_mode);
    if (mode == modes.end()) {
      std::cout << "FAIL: no mode asks for NVIDIA's mode " << nvidia_mode << "\n";
      ++failures;
      continue;
    }
    ++rows;
    // One size, no range (Ultra Performance): the row or column more is the helper's to make the feature at (ngx_backend.hpp).
    const uint32_t more = (lowest == highest ? 1u : 0u);
    check(screen, *mode, optimal, lowest, {highest[0] + more, highest[1] + more});
  }
  // 27 screen sizes, four modes, two features (N's sizes.cpp).
  if (rows != 27 * 4 * 2) {
    std::cout << "FAIL: " << rows << " of NVIDIA's sizes in " << nvidia_sizes.string() << "\n";
    ++failures;
  }

  constexpr auto SCREENS = std::to_array<Size>({
      {1280, 720}, {1366, 768}, {1440, 900}, {1600, 900}, {1680, 1050}, {1920, 1080}, {1920, 1200}, {2048, 1152}, {2103, 1183}, {2194, 1234}, {2351, 1323}, {2560, 1067},
      {2560, 1080}, {2560, 1440}, {2560, 1600}, {2715, 1527}, {2743, 1543}, {2804, 1577}, {2880, 1620}, {2880, 1800}, {3072, 1728}, {3135, 1764}, {3200, 1800}, {3325, 1871},
      {3440, 1440}, {3620, 2036}, {3840, 1080}, {3840, 1600}, {3840, 2160}, {4434, 2494}, {5120, 1440}, {5120, 2160}, {5760, 1080}, {1650, 826}, {3352, 1674}, {3981, 1992},
  });
  for (const Mode& mode : modes) {
    for (const Size& screen : SCREENS) check(screen, mode, std::nullopt, {}, screen);
  }
  std::cout << (failures == 0 ? "PASS" : "FAIL") << " render_sizes: " << cells << " cells (" << rows << " of NVIDIA's own), " << exact << " exactly the size asked for, " << failures << " failures\n";
  return failures;
}

}  // namespace render_sizes
