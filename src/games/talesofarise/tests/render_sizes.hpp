/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The upscaling modes' render sizes (talesofarise_dlss/engine_scale.hpp RenderPercentage) with a game's own table of modes
 * (AA_MODES), as Unreal then draws them: ceil(size x percentage / 100) in floats. On the processor alone. Bars, at 33 screen
 * sizes in steps of 4 and 8 pixels:
 *  - no mode is refused: both sides inside the mode's scales, one scale on both (Evaluate's own tests);
 *  - Performance never below 1/2, Ultra Performance never below 1/3: what the upscalers take [NV: DLSS Programming Guide
 *    3.2.2; XeSS-SR Developer Guide, Dynamic Input Resolution];
 *  - the view fills its buffer: both sides whole steps;
 *  - 4K and 1080p in steps of 4: NVIDIA's own sizes for Quality, Performance and Ultra Performance.
 * Then free window sizes near 2:1, some without a filling size: never refused.
 * The controls (N, not here): Performance rounded to the nearest, each side rounded on its own, 100% where no size fills.
 */

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>

#include "../../talesofarise_dlss/engine_scale.hpp"

namespace render_sizes {

struct Mode {
  std::string name;
  float minimum_scale;
  float maximum_scale;
  float percentage;
  bool round_up;
};

// The failures' count.
inline int Run(std::span<const Mode> modes) {
  constexpr std::array<std::array<uint32_t, 2>, 33> SCREENS = {{
      {1280, 720}, {1366, 768}, {1440, 900}, {1600, 900}, {1680, 1050}, {1920, 1080}, {1920, 1200}, {2048, 1152}, {2103, 1183}, {2194, 1234}, {2351, 1323},
      {2560, 1067}, {2560, 1080}, {2560, 1440}, {2560, 1600}, {2715, 1527}, {2743, 1543}, {2804, 1577}, {2880, 1620}, {2880, 1800}, {3072, 1728}, {3135, 1764},
      {3200, 1800}, {3325, 1871}, {3440, 1440}, {3620, 2036}, {3840, 1080}, {3840, 1600}, {3840, 2160}, {4434, 2494}, {5120, 1440}, {5120, 2160}, {5760, 1080},
  }};
  constexpr std::array<std::array<uint32_t, 2>, 3> WINDOWS = {{{1650, 826}, {3352, 1674}, {3981, 1992}}};
  int failures = 0;
  uint32_t cells = 0;
  const auto check = [&](const std::array<uint32_t, 2>& screen, uint32_t multiple, const Mode& mode, bool must_fill) {
    const float percentage = talesofarise::engine_scale::RenderPercentage(screen[0], screen[1], mode.percentage / 100.f, multiple, mode.round_up);
    std::array<uint32_t, 2> view = {};
    std::array<float, 2> scale = {};
    for (size_t side = 0; side < 2; ++side) {
      view[side] = static_cast<uint32_t>(std::ceil(static_cast<float>(screen[side]) * (percentage / 100.f)));
      scale[side] = static_cast<float>(view[side]) / static_cast<float>(screen[side]);
    }
    std::string fault;
    if (std::ranges::any_of(scale, [&](float share) { return share < mode.minimum_scale || share > mode.maximum_scale; })) {
      fault += " refused";
    }
    if (std::abs(scale[0] - scale[1]) > std::max(2.f / static_cast<float>(screen[0]), 2.f / static_cast<float>(screen[1]))) {
      fault += " two scales";
    }
    if (mode.round_up && std::ranges::any_of(scale, [&](float share) { return share < (mode.percentage / 100.f) - 0.0001f; })) {
      fault += " below the upscalers' range";
    }
    if (must_fill && (view[0] % multiple != 0 || view[1] % multiple != 0)) {
      fault += " does not fill its buffer";
    }
    if (must_fill && multiple == 4 && screen[0] * 9 == screen[1] * 16 && screen[0] % 1920 == 0
        && (mode.name == "Quality" || mode.name == "Performance" || mode.name == "Ultra Performance")
        && view[0] != static_cast<uint32_t>(std::lround(static_cast<float>(screen[0]) * mode.percentage / 100.f))) {
      fault += " not NVIDIA's size";
    }
    ++cells;
    if (fault.empty()) return;
    ++failures;
    std::cout << "FAIL " << screen[0] << "x" << screen[1] << " " << mode.name << ", steps of " << multiple << ": " << view[0] << "x" << view[1] << fault << "\n";
  };
  for (const uint32_t multiple : {4u, 8u}) {
    for (const Mode& mode : modes) {
      for (const auto& screen : SCREENS) check(screen, multiple, mode, true);
      for (const auto& window : WINDOWS) check(window, multiple, mode, false);
    }
  }
  std::cout << (failures == 0 ? "PASS" : "FAIL") << " render_sizes: " << cells << " cells, " << failures << " failures\n";
  return failures;
}

}  // namespace render_sizes
