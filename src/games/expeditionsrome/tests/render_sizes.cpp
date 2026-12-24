/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Expeditions: Rome's upscaling modes through the shared render size test (talesofarise/tests/render_sizes.hpp). Nothing is drawn.
 * Built and run by test/tw_expeditions_unit; -Tests render_sizes.
 */

#include <filesystem>
#include <vector>

#include "../addon.cpp"

#include "../../talesofarise/tests/render_sizes.hpp"

extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return false; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}

int wmain(int argc, wchar_t** argv) {
  if (argc < 2) return 2;  // the add-on's source folder
  using expeditionsrome::dlss_graphics::AAMode;
  std::vector<render_sizes::Mode> modes;
  for (const AAMode mode : {AAMode::DLSS_ULTRA_QUALITY, AAMode::DLSS_QUALITY, AAMode::DLSS_BALANCED, AAMode::DLSS_PERFORMANCE,
                            AAMode::DLSS_ULTRA_PERFORMANCE}) {
    const auto& settings = expeditionsrome::dlss_graphics::AA_MODES[static_cast<size_t>(mode)];
    modes.push_back({.name = settings.name,
                     .minimum_scale = settings.minimum_scale,
                     .maximum_scale = settings.maximum_scale,
                     .percentage = settings.live_percentage,
                     .nvidia_mode = settings.nvidia_mode});
  }
  return render_sizes::Run(modes, std::filesystem::path(argv[1]) / "../talesofarise/tests/nvidia_render_sizes.tsv") == 0 ? 0 : 1;
}
