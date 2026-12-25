/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Expeditions: Rome's leaves and cloth in the wind (talesofarise/tests/leaf_motion.hpp). Built and run by test/tw_expeditions_unit; -Tests leaf_motion.
 */

#include <cstdio>
#include <mutex>
#include <span>

#include "../addon.cpp"

#include "../../talesofarise/tests/leaf_motion.hpp"

extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  std::printf("  log: %s\n", message);
  std::fflush(stdout);
}
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return false; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}

int wmain(int argc, wchar_t** argv) {
  using namespace expeditionsrome::dlss_graphics;  // NOLINT(google-build-using-namespace)
  return leaf_motion::Run({.name = "Expeditions",
                           .host = &LEAF_MOTION,
                           .prepare = __0xB69D8215,
                           .leaf_slot = 3,
                           .depth = DXGI_FORMAT_R32G8X24_TYPELESS,
                           .depth_target = DXGI_FORMAT_D32_FLOAT_S8X24_UINT,
                           .depth_read = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS,
                           .next_frames = [](uint64_t count) {
                             const std::unique_lock lock(state.mutex);
                             state.frame += count;
                           },
                           .set_active = [](bool active) { requested_mode.store(active ? AAMode::DLAA : AAMode::OFF); },
                           .particles = 302,
                           .tessellated = 5},
                          std::span<wchar_t* const>(argv, static_cast<size_t>(argc)));
}
