/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Tales of Arise's leaves in the wind (leaf_motion.hpp). Built and run by test/tw_tales_unit; -Tests leaf_motion.
 */

#include <cstdio>
#include <mutex>
#include <span>

#include "../addon.cpp"

#include "./leaf_motion.hpp"

extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  std::printf("  log: %s\n", message);
  std::fflush(stdout);
}
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return false; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}

int wmain(int argc, wchar_t** argv) {
  using namespace talesofarise::dlss_graphics;  // NOLINT(google-build-using-namespace)
  return leaf_motion::Run({.name = "Tales",
                           .host = &LEAF_MOTION,
                           .prepare = __0x7A1E0D01,
                           .leaf_slot = 6,
                           .depth = DXGI_FORMAT_R24G8_TYPELESS,
                           .depth_target = DXGI_FORMAT_D24_UNORM_S8_UINT,
                           .depth_read = DXGI_FORMAT_R24_UNORM_X8_TYPELESS,
                           .next_frames = [](uint64_t count) {
                             const std::unique_lock lock(state.mutex);
                             state.frame += count;
                           },
                           .set_active = [](bool active) { requested_mode.store(active ? AAMode::DLAA : AAMode::OFF); },
                           .particles = 386},
                          std::span<wchar_t* const>(argv, static_cast<size_t>(argc)));
}
