/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smoke Light's four arrays (dlaa_bridge.h rt_volume_light, rt_volume_age) and when the add-on makes them, by its own code: the page's
// values -> rt_scene::SettingsOf -> Configure -> dlaa_bridge::Prepare.
// 1. the rule, on the processor: made at Game's Look, also with Path-Traced Torch Light; none at Real, without the torches, without
//    their light in smoke, at Simple, and at Auto until the helper has said what Auto is; the row is open exactly where Ultra makes them;
//    Grass in Ray Tracing (R-2509): which settings have grass captured (GrassMet);
// 2. on the graphics card, frame by frame at 4K Ultra, the player switching: made, kept, given back at Real (Windows' count of this
//    process's video memory falls by the arrays), made again; the same for the torches; a graphics card reset (the fence at all ones)
//    and another device make them anew, or none if it is Real then. Windows counts a texture from its first use by the card on: new
//    arrays that nothing cleared are not in the count (run.ps1's mutant not_cleared).
// The helper is this program under the helper's name: it holds the bridge's handles and ends with the session.
// smoke_light_set.exe [rules]: part 1 alone. run.ps1's mutants of the rule must fail there.
#include <windows.h>

#include <d3d11_4.h>
#include <dxgi1_6.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#define RT_LIGHT_LIST 1  // Attila 64's: Torch Light's Real
#include "src/games/twattila/rt_scene.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "tw_smoke_light_set";

extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int level, const char* message) {
  if (level <= 2) std::printf("  log: %s\n", message);
}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t* size) {
  *size = 0;
  return false;
}
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
}

namespace {

namespace bridge_api = twattila::dlaa_bridge;
namespace scene = twattila::rt_scene;
using Microsoft::WRL::ComPtr;
using Cells = std::array<uint32_t, 2>;

constexpr Cells RENDER_SIZE = {3840, 2160};
constexpr Cells NONE = {};
constexpr float SIMPLE = 0.f;
constexpr float AUTO = 1.f;
constexpr float ULTRA = 5.f;
constexpr float REAL = 0.f;

int failures = 0;
void Check(bool passed, const std::string& what) {
  if (!passed) ++failures;
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
}

struct Page {
  scene::Sliders rays = {.sun_shadows = 1.f, .light_glow = 1.f, .smoke_light = ULTRA};
  twattila::feature_settings::AaSliders upscaler = {.method = 5.f};
  Page() = default;
  // Path-Traced Torch Light runs, so Torch Light's row counts.
  static Page Paths(float torch_light) {
    Page page;
    page.rays.torch_di = 1.f;
    page.rays.torch_light = torch_light;
    page.upscaler.ray_reconstruction = 1.f;
    return page;
  }
};

Cells CellsOf(const Page& page) {
  twattila::anti_aliasing::Settings settings = twattila::feature_settings::AaSettings(page.upscaler);
  scene::Configure(scene::SettingsOf(page.rays, page.upscaler, 0.f), &settings);
  return settings.volume_cells;
}

void Rules() {
  const Cells ultra = bridge_api::VolumeCells(bridge_api::RT_VOLUME_ULTRA, RENDER_SIZE[0], RENDER_SIZE[1]);
  const auto row = [](const char* what, const Page& page, const Cells& wanted) {
    const Cells cells = CellsOf(page);
    Check(cells == wanted, std::format("1 {}: {} x {} cells", what, cells[0], cells[1]));
  };
  row("Ultra, the game's torches", {}, ultra);
  row("Ultra, Path-Traced Torch Light at Game's Look", Page::Paths(1.f), ultra);
  row("Torch Light at Real", Page::Paths(REAL), NONE);
  Page page = Page::Paths(REAL);
  page.upscaler.ray_reconstruction = 0.f;
  row("Real chosen, but no Ray Reconstruction for it", page, ultra);
  page = {};
  page.rays.local_lights = 0.f;
  row("without the torches", page, NONE);
  page = {};
  page.rays.light_glow = 0.f;
  row("without torch light in fog and smoke", page, NONE);
  page = {};
  page.rays.smoke_light = SIMPLE;
  row("Simple", page, NONE);
  page.rays.smoke_light = AUTO;
  row("Auto before the helper's word", page, NONE);
  // The row's own greying: by the choice of Torch Light, as the arrays, not by Ray Reconstruction's last answer.
  std::vector<renodx::utils::settings::Setting*> rows;
  float strength = 1.f;
  scene::AppendSettings(&rows, &page.rays, &page.upscaler, true, true, twattila::feature_settings::AA_SECTION, &strength);
  const auto smoke_light = std::ranges::find_if(rows, [](const auto* setting) { return setting->key == "RayTracedSmokeLight"; });
  Check(smoke_light != rows.end(), "1 the row is on the page");
  const auto greyed = [&](const char* what, const Page& values) {
    if (smoke_light == rows.end()) return;
    page = values;
    const auto settings = scene::SettingsOf(page.rays, page.upscaler, 0.f);
    scene::internal::torch_real_wanted.store(settings.torch_real && settings.local_lights);  // as Update
    const bool open = (*smoke_light)->is_enabled();
    Check(open == (CellsOf(page) != NONE), std::format("1 the row, {}: {}", what, open ? "open" : "greyed"));
  };
  greyed("the game's torches", {});
  greyed("Torch Light at Game's Look", Page::Paths(1.f));
  greyed("Torch Light at Real", Page::Paths(REAL));
  Page other = Page::Paths(REAL);
  other.upscaler.ray_reconstruction = 0.f;
  greyed("Real chosen, but no Ray Reconstruction for it", other);
  other = {};
  other.rays.light_glow = 0.f;
  greyed("without torch light in fog and smoke", other);
  other = {};
  other.rays.sun_shadows = 0.f;
  greyed("without Ray-Traced Shadows", other);
  other = {};
  other.upscaler.method = 0.f;
  greyed("without an upscaler", other);
  scene::internal::torch_real_wanted.store(false);
  scene::internal::runtime.traced_size = {};
  // A helper that takes compact draws (the swaying copies), then one that takes none: every blade stands still in its rays.
  const auto answers = std::make_unique<bridge_api::Shared>();
  uint8_t set_data = 0;
  bridge_api::Shared* const shared_before = std::exchange(bridge_api::bridge.shared, answers.get());
  uint8_t* const sets_before = std::exchange(bridge_api::bridge.cluster_data, &set_data);
  answers->rt_compact_ok = 1;
  const auto grass = [](const char* what, const scene::Settings& settings, bool wanted) {
    scene::internal::runtime.settings = settings;
    Check(scene::internal::GrassMet() == wanted, std::format("1 grass, {}: {}", what, wanted ? "captured" : "left out"));
  };
  grass("the torches alone, Sun and Contact", {.sun_shadows = false, .ambient_occlusion = false, .local_lights = true}, false);
  grass("the torches alone, Every Ray", {.sun_shadows = false, .ambient_occlusion = false, .local_lights = true, .grass_every_ray = true}, true);
  grass("Every Ray, no torch shadows", {.sun_shadows = false, .ambient_occlusion = false, .local_lights = false, .grass_every_ray = true}, false);
  grass("Every Ray without Swaying Grass Shadows", {.sun_shadows = false, .ambient_occlusion = false, .local_lights = true, .grass_sway = false, .grass_every_ray = true}, false);
  grass("Every Ray, Swaying Shadows Range 50 m", {.sun_shadows = false, .ambient_occlusion = false, .local_lights = true, .grass_every_ray = true, .sway_range = 50.f}, false);
  answers->rt_compact_ok = 0;
  grass("Every Ray on a card without swaying copies", {.sun_shadows = false, .ambient_occlusion = false, .local_lights = true, .grass_every_ray = true}, false);
  bridge_api::bridge.shared = shared_before;
  bridge_api::bridge.cluster_data = sets_before;
  scene::internal::runtime.settings = {};
  row("before the first trace", {}, NONE);
  scene::internal::runtime.traced_size = RENDER_SIZE;
}

struct Device {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  ComPtr<IDXGIAdapter3> adapter;
  Device() {
    ComPtr<IDXGIFactory6> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())))
        || FAILED(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(adapter.GetAddressOf())))
        || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
      std::printf("FAIL no graphics card\n");
      std::exit(2);
    }
  }
  // Megabytes of video memory this process holds, once the count stands still for half a second (D3D11 lets released textures go later).
  uint64_t Memory() const {
    uint64_t last = 0;
    for (int same = 0, polls = 0; same < 5 && polls < 60; ++polls) {
      context->Flush();
      Sleep(100);
      DXGI_QUERY_VIDEO_MEMORY_INFO video = {};
      adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &video);
      const uint64_t now = video.CurrentUsage >> 20;
      same = ((now == last) ? same + 1 : 0);
      last = now;
    }
    return last;
  }
};

void Switches() {
  const auto& bridge = bridge_api::bridge;
  Device game;
  // A frame as the add-on's: the page's values, then the set.
  const auto frame = [&](const Device& device, const Page& page) {
    return bridge_api::Prepare(device.device.Get(), 64, 36, false, true, DXGI_FORMAT_UNKNOWN, false, bridge_api::UPSCALER_DLSS, bridge_api::FG_BACKEND_DLSS, 0u, false,
                               {.volume_cells = CellsOf(page)});
  };
  const auto made = [&](const Device& device) {
    bool all = true;
    for (size_t set = 0; set < 2; ++set) {
      for (const auto& [texture, handle] : {std::pair{&bridge.rt_volume_light[set], bridge.shared->rt_volume_light[set]},
                                            std::pair{&bridge.rt_volume_age[set], bridge.shared->rt_volume_age[set]}}) {
        if (!texture->texture || handle == 0) return false;
        D3D11_TEXTURE2D_DESC desc = {};
        texture->texture->GetDesc(&desc);
        ComPtr<ID3D11Device> owner;
        texture->texture->GetDevice(owner.GetAddressOf());
        all = all && desc.Width == 960 && desc.Height == 540 && desc.ArraySize == bridge_api::RT_VOLUME_SLICES && owner == device.device;
      }
    }
    return all;
  };
  const auto none = [&] {
    return !bridge.rt_volume_light[0].texture && !bridge.rt_volume_light[1].texture && !bridge.rt_volume_age[0].texture && !bridge.rt_volume_age[1].texture
           && bridge.shared->rt_volume_light[0] == 0 && bridge.shared->rt_volume_light[1] == 0 && bridge.shared->rt_volume_age[0] == 0 && bridge.shared->rt_volume_age[1] == 0;
  };
  const Page looks = Page::Paths(1.f);
  const Page real = Page::Paths(REAL);
  Page no_torches = looks;
  no_torches.rays.local_lights = 0.f;

  Check(frame(game, real) && none(), "2 a start at Real: none");
  const uint64_t without = game.Memory();
  Check(frame(game, looks) && made(game), std::format("2 Game's Look: four arrays, 960 x 540 x {}", bridge_api::RT_VOLUME_SLICES));
  const uint64_t with = game.Memory();
  const uint32_t generation = bridge.shared->generation;
  ID3D11Texture2D* const kept = bridge.rt_volume_light[0].texture.Get();
  Check(frame(game, looks) && bridge.shared->generation == generation && bridge.rt_volume_light[0].texture.Get() == kept, "2 the next frame keeps them");
  Check(frame(game, real) && none() && bridge.shared->generation != generation, "2 switched to Real: given back");
  const uint64_t given_back = game.Memory();
  constexpr uint64_t TEXELS_MB = (uint64_t{960} * 540 * bridge_api::RT_VOLUME_SLICES * (8 + 1) * 2) >> 20;
  Check(with >= without + TEXELS_MB && given_back <= without + 8,
        std::format("2 video memory: {} MB at Real, {} MB at Game's Look (+{}; the texels alone are {}), {} MB back at Real", without, with, with - without, TEXELS_MB, given_back));
  Check(frame(game, looks) && made(game), "2 back at Game's Look: made again");
  Check(frame(game, no_torches) && none(), "2 the torches switched off: given back");
  Check(frame(game, looks) && made(game), "2 the torches on again: made again");
  Page picked = looks;
  picked.rays.smoke_light = AUTO;
  Check(frame(game, picked) && none(), "2 Auto before the helper's word: none");
  bridge.shared->rt_volume_auto = bridge_api::RT_VOLUME_ULTRA;
  Check(frame(game, picked) && made(game), "2 Auto once the helper said Ultra: made");

  // A graphics card reset as the add-on sees it: the shared fence at all ones.
  const auto reset = [&] {
    ComPtr<ID3D11DeviceContext4> context;
    if (FAILED(game.context.As(&context)) || FAILED(context->Signal(bridge.fence.Get(), UINT64_MAX))) return false;
    context->Flush();
    for (int polls = 0; polls < 2000 && bridge.fence->GetCompletedValue() != UINT64_MAX; ++polls) Sleep(1);
    return bridge.fence->GetCompletedValue() == UINT64_MAX;
  };
  Check(frame(game, looks) && made(game), "2 Ultra again");
  const uint32_t before_reset = bridge.shared->generation;
  Check(reset(), "2 the fence at all ones");
  Check(frame(game, looks) && made(game) && bridge.shared->generation != before_reset, "2 after a reset: made anew");
  Check(frame(game, real) && none() && reset() && frame(game, real) && none(), "2 a reset at Real: none");
  Check(frame(game, looks) && made(game), "2 Game's Look after it: made");
  const Device second;
  Check(frame(second, looks) && made(second), "2 another device: made on that one");
  Check(frame(second, real) && none() && frame(second, looks) && made(second), "2 switched there: given back, made again");
  bridge_api::Shutdown();
}

}  // namespace

int main(int argc, char** argv) {
  if (argc > 1 && std::strcmp(argv[1], "rules") != 0) {
    // The helper: alive until the session's first request (its end) or the game's.
    const auto game_process = static_cast<DWORD>(std::strtoul(argv[1], nullptr, 10));
    const std::array<HANDLE, 2> ends = {OpenProcess(SYNCHRONIZE, FALSE, game_process),
                                        OpenEventW(SYNCHRONIZE, FALSE, std::format(L"Local\\RenoDX_TW_DLAA_{}_request", game_process).c_str())};
    if (ends[0] == nullptr || ends[1] == nullptr) return 1;
    WaitForMultipleObjects(2, ends.data(), FALSE, INFINITE);
    return 0;
  }
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  scene::internal::smoke_light_installed = true;
  scene::internal::runtime.traced_size = RENDER_SIZE;
  Rules();
  if (argc == 1) Switches();
  std::printf("tw_smoke_light_set: %d failures: %s\n", failures, (failures == 0) ? "PASS" : "FAIL");
  return (failures == 0) ? 0 : 1;
}
