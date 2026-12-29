/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Both Unreal games' question for NVIDIA's own render size (talesofarise_dlss/upscaling.hpp AskOptimalSize) with the real helper
 * (renodx-tw-dlaa64.exe beside this exe) and the graphics card, no game: at two screens, for DLSS and Ray Reconstruction,
 *  - CONTROL: the helper answers and nobody asks: no size after three seconds;
 *  - asked before each frame: at last an answer, that frame still the game's, the next one upscaled;
 *  - each mode's size is the one NGX's own query gave (nvidia_render_sizes.tsv);
 *  - off and on again (a new set, its sizes known) with a game that keeps its own size: DLSS takes it at once in the mode's
 *    range, Ultra Performance and Ray Reconstruction after three frames, never later.
 * Run by hand, not by test/tw_tales_unit (it has no helper): in the helper's folder, under a shared ticket of the GPU lock. Its
 * argument: the add-on's source folder.
 */

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>

#include <d3d11_4.h>

#include "../../talesofarise_dlss/upscaling.hpp"
#include "./warp.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Tales asked_sizes test";
// The three names by which reshade.hpp finds its log.
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return false; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::cout << "  log: " << message << "\n"; }

int wmain(int argc, wchar_t** argv) {
  if (argc < 2) return 2;  // the add-on's source folder
  namespace bridge = twattila::dlaa_bridge;
  namespace upscaling = talesofarise::upscaling;
  using Size = std::array<uint32_t, 2>;
  int failures = 0;
  const auto expect = [&](bool passed, const std::string& what) {
    std::cout << (passed ? "ok   " : "FAIL ") << what << std::endl;
    failures += passed ? 0 : 1;
  };
  try {
    // What NGX answered: feature, output, mode, optimal size, ...
    const auto nvidias = [&](const std::string& feature, const Size& output, uint32_t mode) -> Size {
      std::ifstream table(std::filesystem::path(argv[1]) / "tests/nvidia_render_sizes.tsv");
      for (std::string line; std::getline(table, line);) {
        std::istringstream row(line);
        std::string name;
        Size screen = {};
        uint32_t row_mode = 0;
        Size size = {};
        if (row >> name >> screen[0] >> screen[1] >> row_mode >> size[0] >> size[1]; name == feature && screen == output && row_mode == mode) return size;
      }
      throw std::runtime_error("no row in nvidia_render_sizes.tsv");
    };
    warp::ComPtr<ID3D11DeviceContext> context;
    const auto device = warp::Device(&context);
    if (!bridge::HelperInstalled()) throw std::runtime_error("no renodx-tw-dlaa64.exe beside this exe");
    SetEnvironmentVariableW(L"RENODX_TW_TEST_NO_NEWER_MODELS", L"1");
    constexpr ULONGLONG LIMIT_MS = 90000;
    for (const Size output : {Size{3840, 2160}, Size{1920, 1080}}) {
      for (const uint32_t ray_reconstruction : {0u, 1u}) {
        const std::string feature = (ray_reconstruction != 0 ? "RR" : "SR");
        const std::string label = feature + " " + std::to_string(output[0]) + "x" + std::to_string(output[1]) + ": ";
        upscaling::SetUse({.upscaler = bridge::UPSCALER_DLSS + 1, .ray_reconstruction = ray_reconstruction, .width = output[0], .height = output[1]});
        if (ray_reconstruction == 0) {
          expect(!upscaling::OptimalSize(bridge::RENDER_SIZES_QUALITY), label + "a new screen before its bridge: no size of the last one's");
          upscaling::internal::size_asks.fill(120);  // the last set's were used up: a new set asks again
        }
        const ULONGLONG started = GetTickCount64();
        while (!upscaling::PrepareBridge(device.Get()) || !bridge::HelperAnswers()) {
          if (bridge::bridge.failed || GetTickCount64() - started > LIMIT_MS) throw std::runtime_error("the helper did not start: " + bridge::bridge.status);
          Sleep(20);
        }
        Sleep(3000);
        expect(!bridge::NgxRenderSizes(ray_reconstruction != 0 ? bridge::RENDER_SIZES_RR : bridge::RENDER_SIZES_DLSS, output), label + "control: without the question no size");
        uint32_t asked = 0;
        for (; upscaling::AskOptimalSize(context.Get(), bridge::RENDER_SIZES_BALANCED, nvidias(feature, output, bridge::RENDER_SIZES_BALANCED)); ++asked) {
          if (GetTickCount64() - started > LIMIT_MS) throw std::runtime_error(label + "no answer: " + bridge::bridge.status);
          context->Flush();
          Sleep(100);
          upscaling::PrepareBridge(device.Get());
        }
        expect(asked != 0, label + "the answer took " + std::to_string(asked) + " frames without the upscaler");
        // Not DLSS's answer in its place (OptimalSize takes that one until then, the same numbers).
        expect(bridge::NgxRenderSizes(ray_reconstruction != 0 ? bridge::RENDER_SIZES_RR : bridge::RENDER_SIZES_DLSS, output).has_value(), label + "its own question is answered");
        for (const uint32_t mode : {bridge::RENDER_SIZES_QUALITY, bridge::RENDER_SIZES_BALANCED, bridge::RENDER_SIZES_PERFORMANCE, bridge::RENDER_SIZES_ULTRA_PERFORMANCE}) {
          const std::optional<Size> size = upscaling::OptimalSize(mode);
          const Size wanted = nvidias(feature, output, mode);
          expect(size == wanted, label + "mode " + std::to_string(mode) + " draws " + (size ? std::to_string((*size)[0]) + "x" + std::to_string((*size)[1]) : "no size of NVIDIA's")
                                     + ", NGX's " + std::to_string(wanted[0]) + "x" + std::to_string(wanted[1]));
        }
        for (const uint32_t mode : {bridge::RENDER_SIZES_QUALITY, bridge::RENDER_SIZES_ULTRA_PERFORMANCE}) {
          bridge::Release(true);
          upscaling::internal::late_frames = 0;
          const Size optimal = nvidias(feature, output, mode);
          const uint32_t wanted = (ray_reconstruction == 0 && mode == bridge::RENDER_SIZES_QUALITY) ? 0 : 3;
          uint32_t kept = 0;
          while (kept < 10 && upscaling::PrepareBridge(device.Get()) && upscaling::AskOptimalSize(context.Get(), mode, {optimal[0] + 13, optimal[1] + 7})) ++kept;
          expect(kept == wanted, label + "a new set, its sizes known, the game's own size drawn in mode " + std::to_string(mode) + ": " + std::to_string(kept)
                                     + " frames kept, " + std::to_string(wanted) + " expected");
        }
      }
    }
    bridge::Shutdown();
  } catch (const std::exception& error) {
    std::cout << "FAIL asked_sizes: " << error.what() << "\n";
    ++failures;
  }
  std::cout << (failures == 0 ? "asked_sizes: all passed\n" : "asked_sizes: FAILED\n");
  return failures == 0 ? 0 : 1;
}
