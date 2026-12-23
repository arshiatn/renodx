/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * GT-VBAO at every ambient occlusion quality a level can ask for: the add-on's own OnPresent over stand-ins for Unreal's
 * variables (r.AmbientOcclusionLevels, r.AmbientOcclusionMaxQuality). GT-VBAO replaces the final pass of the highest quality
 * alone, so under it Unreal must be asked for that quality (-100) and one level, and get its own values back after.
 * Bars: levels -1 (the game's: the quality chooses) and 3 -> 1, 0 (off) stays 0; quality 100 and 50 -> -100; both the game's
 * again without GT-VBAO; without it from the start nothing is written.
 * Planted fault: the rule before (the lesser of the level count and 1, the quality left alone) must miss -1 and the quality.
 * Built and run by test/tw_expeditions_unit/run.ps1; -Tests ao_quality. Nothing is drawn.
 */

#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

#include <d3d11_1.h>
#include <wrl/client.h>

#include "../addon.cpp"
#include "./reshade_mocks.hpp"

using namespace expeditionsrome::dlss_graphics;  // NOLINT(google-build-using-namespace)

extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return false; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}

int main() {
  try {
    mock::Device device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.native.GetAddressOf(), nullptr,
                                 context.GetAddressOf()))) {
      throw std::runtime_error("no device");
    }
    mock::Swapchain swapchain;
    swapchain.owner = &device;
    state.device = &device;
    aa_sliders.method = 0.f;
    live_scale_row = 0.f;
    graphics.searched = true;
    graphics.available = true;
    std::array<int32_t, 2> levels = {};
    std::array<float, 2> quality = {};
    graphics.entries[AO_LEVELS].cvar = {.values = {&levels[0], &levels[1]}, .is_int = true};
    graphics.entries[AO_MAX_QUALITY].cvar = {.values = {&quality[0], &quality[1]}};
    float row = 0.f;
    float constant = 0.f;
    ao_method_row = &row;
    ao_method_constant = &constant;
    const auto present = [&] { expeditionsrome::dlss_graphics::OnPresent(nullptr, &swapchain, nullptr, nullptr, 0, nullptr); };

    bool passed = true;
    uint32_t caught = 0;
    for (const auto& [game_levels, game_quality] : {std::pair{-1, 100.f}, std::pair{-1, 50.f}, std::pair{3, 50.f}, std::pair{0, 50.f}}) {
      levels = {game_levels, game_levels};
      quality = {game_quality, game_quality};
      row = 0.f;
      present();
      const bool untouched = levels[0] == game_levels && quality[0] == game_quality;
      row = 1.f;
      present();
      present();
      const int wanted = (game_levels == 0 ? 0 : 1);
      const bool replaced = levels[0] == wanted && levels[1] == wanted && quality[0] == -100.f && quality[1] == -100.f;
      const int seen_levels = levels[0];
      const float seen_quality = quality[0];
      row = 0.f;
      present();
      const bool restored = levels[0] == game_levels && quality[0] == game_quality;
      const bool good = untouched && replaced && restored;
      passed = passed && good;
      // The rule before this fix.
      caught += static_cast<uint32_t>(std::min(game_levels, 1) != wanted || game_quality != -100.f);
      std::cout << "game's levels " << game_levels << ", quality " << game_quality << ": under GT-VBAO " << seen_levels << " / " << seen_quality
                << (restored ? ", back after" : ", NOT BACK") << (good ? "" : "  MISSED") << "\n";
    }
    std::cout << "planted fault, the rule before: caught in " << caught << " of 4\n";
    if (!passed || caught != 4) throw std::runtime_error("a bar is missed (above)");
    std::cout << "PASS ao_quality\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "FAIL ao_quality: " << error.what() << '\n';
    return 1;
  }
}
