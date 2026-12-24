/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Tales of Arise's upscaling modes through the shared render size test (talesofarise/tests/render_sizes.hpp), and whose size a mode
 * gets from the helper's answers (talesofarise_dlss/upscaling.hpp OptimalSize, both games'). Nothing is drawn, no helper starts.
 * The controls (N, not here): FSR with NVIDIA's size, Ray Reconstruction with DLSS's.
 * Built and run by test/tw_tales_unit; -Tests render_sizes.
 */

#include <array>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <vector>

#include "../addon.cpp"

#include "./render_sizes.hpp"

extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return false; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}

int wmain(int argc, wchar_t** argv) {
  if (argc < 2) return 2;  // the add-on's source folder
  using talesofarise::dlss_graphics::AAMode;
  std::vector<render_sizes::Mode> modes;
  for (const AAMode mode : {AAMode::DLSS_ULTRA_QUALITY, AAMode::DLSS_QUALITY, AAMode::DLSS_BALANCED, AAMode::DLSS_PERFORMANCE,
                            AAMode::DLSS_ULTRA_PERFORMANCE}) {
    const auto& settings = talesofarise::dlss_graphics::AA_MODES[static_cast<size_t>(mode)];
    modes.push_back({.name = settings.name,
                     .minimum_scale = settings.minimum_scale,
                     .maximum_scale = settings.maximum_scale,
                     .percentage = settings.live_percentage,
                     .nvidia_mode = settings.nvidia_mode});
  }
  int failures = render_sizes::Run(modes, std::filesystem::path(argv[1]) / "tests/nvidia_render_sizes.tsv");

  // The helper's answers at 2194x1234, a size of its own for each feature.
  namespace bridge = twattila::dlaa_bridge;
  using Size = std::array<uint32_t, 2>;
  const auto shared = std::make_unique<bridge::Shared>();
  shared->render_sizes_output_width = 2194;
  shared->render_sizes_output_height = 1234;
  shared->render_sizes[bridge::RENDER_SIZES_DLSS][bridge::RENDER_SIZES_QUALITY] = {.width = 1463, .height = 823};
  shared->render_sizes[bridge::RENDER_SIZES_RR][bridge::RENDER_SIZES_QUALITY] = {.width = 1465, .height = 825};
  bridge::bridge.shared = shared.get();
  bridge::bridge.width = 2194;
  bridge::bridge.height = 1234;
  const auto check = [&failures](const char* what, uint32_t upscaler, uint32_t ray_reconstruction, uint32_t mode, const std::optional<Size>& wanted) {
    talesofarise::upscaling::SetUse({.upscaler = upscaler, .ray_reconstruction = ray_reconstruction});
    const bool passed = talesofarise::upscaling::OptimalSize(mode) == wanted;
    std::cout << (passed ? "PASS: " : "FAIL: ") << what << "\n";
    failures += (passed ? 0 : 1);
  };
  constexpr uint32_t DLSS = bridge::UPSCALER_DLSS + 1;
  constexpr uint32_t QUALITY = bridge::RENDER_SIZES_QUALITY;
  check("NGX not asked yet: no size", DLSS, 0, QUALITY, std::nullopt);
  shared->render_sizes_known = 1u << bridge::RENDER_SIZES_DLSS;
  check("DLSS: its size", DLSS, 0, QUALITY, Size{1463, 823});
  check("Ray Reconstruction not asked yet: no size", DLSS, 1, QUALITY, std::nullopt);
  shared->render_sizes_known |= 1u << bridge::RENDER_SIZES_RR;
  check("Ray Reconstruction: its own size", DLSS, 1, QUALITY, Size{1465, 825});
  bridge::bridge.rr_refused = true;
  check("Ray Reconstruction refused: DLSS's size", DLSS, 1, QUALITY, Size{1463, 823});
  bridge::bridge.rr_refused = false;
  check("FSR: no size of NVIDIA's", bridge::UPSCALER_FSR + 1, 0, QUALITY, std::nullopt);
  check("XeSS: no size of NVIDIA's", bridge::UPSCALER_XESS + 1, 0, QUALITY, std::nullopt);
  check("Custom: no size of NVIDIA's", DLSS, 0, bridge::RENDER_SIZES_MODES, std::nullopt);
  check("a mode NGX gives none for", DLSS, 0, bridge::RENDER_SIZES_BALANCED, std::nullopt);
  bridge::bridge.width = 1920;
  check("another output size: no size", DLSS, 0, QUALITY, std::nullopt);
  bridge::bridge.shared = nullptr;
  std::cout << (failures == 0 ? "PASS" : "FAIL") << " render sizes and their source\n";
  return failures == 0 ? 0 : 1;
}
