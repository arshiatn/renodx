/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Tales of Arise's upscaling modes through the shared render size test (talesofarise/tests/render_sizes.hpp), and whose size a mode
 * gets from the helper's answers (talesofarise_dlss/upscaling.hpp OptimalSize, both games'). Nothing is drawn, no helper starts.
 * Both games' Evaluate ask for the answers before they evaluate (their text; the question itself: asked_sizes.cpp).
 * The controls (N, not here): FSR with NVIDIA's size, Ray Reconstruction with DLSS's, a game that does not ask.
 * Built and run by test/tw_tales_unit; -Tests render_sizes.
 */

#include <array>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../addon.cpp"

#include "./render_sizes.hpp"
#include "./warp.hpp"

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
  shared->render_sizes[bridge::RENDER_SIZES_DLSS][bridge::RENDER_SIZES_QUALITY] = {.width = 1463, .height = 823, .min_width = 1097, .min_height = 617, .max_width = 2194, .max_height = 1234};
  shared->render_sizes[bridge::RENDER_SIZES_DLSS][bridge::RENDER_SIZES_ULTRA_PERFORMANCE] = {.width = 731, .height = 411, .min_width = 731, .min_height = 411, .max_width = 731, .max_height = 411};
  shared->render_sizes[bridge::RENDER_SIZES_RR][bridge::RENDER_SIZES_QUALITY] = {.width = 1465, .height = 825, .min_width = 1097, .min_height = 617, .max_width = 2194, .max_height = 1234};
  bridge::bridge.shared = shared.get();
  bridge::bridge.width = 2194;
  bridge::bridge.height = 1234;
  const auto check = [&failures](const char* what, uint32_t upscaler, uint32_t ray_reconstruction, uint32_t mode, const std::optional<Size>& wanted,
                                const Size& screen = {2194, 1234}) {
    talesofarise::upscaling::SetUse({.upscaler = upscaler, .ray_reconstruction = ray_reconstruction, .width = screen[0], .height = screen[1]});
    const bool passed = talesofarise::upscaling::OptimalSize(mode) == wanted;
    std::cout << (passed ? "PASS: " : "FAIL: ") << what << "\n";
    failures += (passed ? 0 : 1);
  };
  constexpr uint32_t DLSS = bridge::UPSCALER_DLSS + 1;
  constexpr uint32_t QUALITY = bridge::RENDER_SIZES_QUALITY;
  check("NGX not asked yet: no size", DLSS, 0, QUALITY, std::nullopt);
  shared->render_sizes_known = 1u << bridge::RENDER_SIZES_DLSS;
  check("DLSS: its size", DLSS, 0, QUALITY, Size{1463, 823});
  check("Ray Reconstruction not asked yet: DLSS's size", DLSS, 1, QUALITY, Size{1463, 823});
  shared->render_sizes_known |= 1u << bridge::RENDER_SIZES_RR;
  check("Ray Reconstruction: its own size", DLSS, 1, QUALITY, Size{1465, 825});
  bridge::bridge.rr_refused = true;
  check("Ray Reconstruction refused: DLSS's size", DLSS, 1, QUALITY, Size{1463, 823});
  bridge::bridge.rr_refused = false;
  check("FSR: no size of NVIDIA's", bridge::UPSCALER_FSR + 1, 0, QUALITY, std::nullopt);
  check("XeSS: no size of NVIDIA's", bridge::UPSCALER_XESS + 1, 0, QUALITY, std::nullopt);
  check("Custom: no size of NVIDIA's", DLSS, 0, bridge::RENDER_SIZES_MODES, std::nullopt);
  check("a mode NGX gives none for", DLSS, 0, bridge::RENDER_SIZES_BALANCED, std::nullopt);
  const auto ray_reconstructions = std::exchange(shared->render_sizes[bridge::RENDER_SIZES_RR][QUALITY], {});
  check("Ray Reconstruction gives none for good: DLSS's size", DLSS, 1, QUALITY, Size{1463, 823});
  shared->render_sizes[bridge::RENDER_SIZES_RR][QUALITY] = ray_reconstructions;
  // The bridge is prepared by an evaluation, and that needs a frame in the mode's range: the last screen's size kept it away.
  check("a new screen, the bridge still the last one's: no size", DLSS, 0, QUALITY, std::nullopt, {1920, 1080});
  bridge::bridge.width = 1920;
  check("the bridge is the new screen's, the answer the last one's: no size", DLSS, 0, QUALITY, std::nullopt, {1920, 1234});

  // Whose frames wait for an answer: none without a helper that can give one, or a mode that needs one.
  const auto runs = [&failures](const char* what, uint32_t upscaler, uint32_t mode, const Size& drawn = {1463, 823}) {
    talesofarise::upscaling::SetUse({.upscaler = upscaler, .width = 2194, .height = 1234});
    const bool passed = !talesofarise::upscaling::AskOptimalSize(nullptr, mode, drawn);
    std::cout << (passed ? "PASS: " : "FAIL: ") << what << ": the frame is upscaled\n";
    failures += (passed ? 0 : 1);
  };
  runs("a helper that does not answer yet", DLSS, QUALITY);
  shared->ready = bridge::READY_WARMING;
  runs("a helper that still warms", DLSS, QUALITY);
  shared->ready = bridge::READY_WARMED;
  runs("FSR", bridge::UPSCALER_FSR + 1, QUALITY);
  runs("Custom", DLSS, bridge::RENDER_SIZES_MODES);
  bridge::bridge.width = 2194;
  runs("a known size", DLSS, QUALITY);
  // The size before NVIDIA's is still under way in Unreal: DLSS takes it with the mode's feature, what has one size alone
  // waits, but never for good.
  const auto waits = [&failures](const char* what, uint32_t ray_reconstruction, uint32_t mode, const Size& drawn, uint32_t wanted) {
    talesofarise::upscaling::internal::late_frames = 0;
    talesofarise::upscaling::SetUse({.upscaler = DLSS, .ray_reconstruction = ray_reconstruction, .width = 2194, .height = 1234});
    uint32_t kept = 0;
    while (kept < 100 && talesofarise::upscaling::AskOptimalSize(nullptr, mode, drawn)) ++kept;
    std::cout << (kept == wanted ? "PASS: " : "FAIL: ") << what << ": another size than NVIDIA's waits " << kept << " frames, " << wanted << " expected\n";
    failures += (kept == wanted ? 0 : 1);
  };
  waits("DLSS, in the mode's range", 0, QUALITY, {1464, 824}, 0);
  waits("DLSS, below the mode's range", 0, QUALITY, {1096, 616}, 3);
  waits("DLSS Ultra Performance", 0, bridge::RENDER_SIZES_ULTRA_PERFORMANCE, {732, 412}, 3);
  waits("Ray Reconstruction", 1, QUALITY, {1464, 824}, 3);
  // No percentage gives 1465x825 of 2194x1234: Unreal draws one side a pixel longer (engine_scale::RenderPercentage).
  waits("Ray Reconstruction, NVIDIA's own size drawn", 1, QUALITY, {1466, 825}, 0);
  bridge::bridge.width = 0;
  bridge::bridge.shared = nullptr;

  // Nothing but Evaluate asks NGX in these add-ons: without its question every mode draws the share for ever.
  for (const char* game : {"talesofarise", "expeditionsrome"}) {
    const std::string text = warp::Read(std::filesystem::path(argv[1]) / ".." / game / "dlss_graphics.hpp");
    const size_t evaluate = text.find("bool Evaluate(Frame* frame, bool replace) {");
    const size_t asks = text.find("if (talesofarise::upscaling::AskOptimalSize(context, AA_MODES[static_cast<size_t>(frame->mode)].nvidia_mode, {frame->render_width, frame->render_height})) {");
    const size_t evaluates = text.find("dlaa_bridge::Evaluate(context");
    const bool passed = evaluate != std::string::npos && asks != std::string::npos && evaluates != std::string::npos && evaluate < asks && asks < evaluates;
    std::cout << (passed ? "PASS: " : "FAIL: ") << game << ": Evaluate asks NGX for the mode's size before it evaluates\n";
    failures += (passed ? 0 : 1);
  }
  std::cout << (failures == 0 ? "PASS" : "FAIL") << " render sizes and their source\n";
  return failures == 0 ? 0 : 1;
}
