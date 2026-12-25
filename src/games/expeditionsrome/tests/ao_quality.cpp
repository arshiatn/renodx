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
 * Then: the passes left out under the rays' ambient occlusion are the game's 20 pixel shaders named
 * FPostProcessAmbientOcclusion* in its shader library; and without Live Render Scale the volumetric fog's cell follows the
 * size the game draws at.
 * Built and run by test/tw_expeditions_unit/run.ps1; -Tests ao_quality. Nothing is drawn.
 */

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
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
    // An empty file stands in for the helper, whose presence alone lets the upscalers' rows count (nothing starts it here).
    const std::wstring helper = twattila::dlaa_bridge::internal::HelperPath();
    std::ofstream(helper.c_str()).put('\0');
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
    // Setup 0 and 1; levels and final passes by their quality (the name's last digit; 3 and 4 share a level's shader).
    constexpr std::array<uint32_t, 20> NAMED_AO_SHADERS = {
        0xFB43A251, 0x73FDC01C, 0x79A13949, 0x0BE02F3E, 0xF812B167, 0x2491478D, 0x55663184, 0xF6987920, 0x9634A481, 0xA45907DE,
        0x4A442C07, 0xDA1B49DC, 0xFA5B705F, 0xB8250076, 0xBD381E21, 0xEBACB737, 0xCA99DB5D, 0x98FFDD73, 0x0D066F00, 0x31A1C68C};
    auto named = NAMED_AO_SHADERS;
    auto left_out = expeditionsrome::dlss::ray_tracing::internal::GAME_AO_SHADERS;
    std::ranges::sort(named);
    std::ranges::sort(left_out);
    if (!std::ranges::equal(named, left_out)) throw std::runtime_error("the game's ambient occlusion passes are not the 20 named ones");
    std::cout << "the game's 20 ambient occlusion passes: all in the list\n";

    // Live Render Scale off, the game at half the screen's size (its own Screen Percentage): the fog's cell halves.
    std::array<int32_t, 2> fog_cell = {16, 16};
    graphics.entries[VOLUMETRIC_FOG_CELL].cvar = {.values = {&fog_cell[0], &fog_cell[1]}, .is_int = true};
    state.width = 3840;
    state.height = 2160;
    aa_sliders.method = 6.f;
    aa_sliders.dlss_mode = 4.f;
    aa_sliders.effects_at_output = 1.f;
    seen_input.store(1920u | (uint64_t{1080} << 32));
    present();
    const int half_cell = fog_cell[0];
    seen_input.store(3840u | (uint64_t{2160} << 32));
    present();
    const int full_cell = fog_cell[0];
    DeleteFileW(helper.c_str());
    std::cout << "volumetric fog cell of 16, Live Render Scale off: " << half_cell << " at half the size, " << full_cell << " at the full one\n";
    if (half_cell != 8 || full_cell != 16) throw std::runtime_error("the fog's cell does not follow the size the game draws at");
    std::cout << "PASS ao_quality\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "FAIL ao_quality: " << error.what() << '\n';
    return 1;
  }
}
