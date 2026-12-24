/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Tales of Arise's upscaling modes through the shared render size test (talesofarise/tests/render_sizes.hpp). Nothing is drawn.
 * Built and run by test/tw_tales_unit; -Tests render_sizes.
 */

#include <vector>

#include "../addon.cpp"

#include "./render_sizes.hpp"

extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return false; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}

int main() {
  using talesofarise::dlss_graphics::AAMode;
  std::vector<render_sizes::Mode> modes;
  for (const AAMode mode : {AAMode::DLSS_ULTRA_QUALITY, AAMode::DLSS_QUALITY, AAMode::DLSS_BALANCED, AAMode::DLSS_PERFORMANCE,
                            AAMode::DLSS_ULTRA_PERFORMANCE}) {
    const auto& settings = talesofarise::dlss_graphics::AA_MODES[static_cast<size_t>(mode)];
    modes.push_back({.name = settings.name,
                     .minimum_scale = settings.minimum_scale,
                     .maximum_scale = settings.maximum_scale,
                     .percentage = settings.live_percentage,
                     .round_up = mode == AAMode::DLSS_PERFORMANCE || mode == AAMode::DLSS_ULTRA_PERFORMANCE});
  }
  return render_sizes::Run(modes) == 0 ? 0 : 1;
}
