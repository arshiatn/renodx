/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smoke Light's six arrays and two tables (dlaa_bridge.h rt_volume_light, _age, _all, _torches) and when the add-on makes them, by its own code: the page's
// values -> rt_scene::SettingsOf -> Configure -> dlaa_bridge::Prepare.
// Without them two arrays with their age for the sun's share alone (PrepareOptions::volume_sun), wherever the rays shadow the sun or the fog.
// 1. the rule, on the processor: made at Game's Look and at Real; none without the torches, without their light in smoke, at Simple,
//    and at Auto until the helper has said what Auto is; the row is open exactly where Ultra makes them;
//    Grass in Ray Tracing (R-2509): which settings have grass captured (GrassMet);
// 2. on the graphics card, frame by frame at 4K Ultra (and Low, Medium, Low), the player switching: made, kept, also at Real, given back at Simple (Windows' count of
//    this process's video memory falls by the arrays), made again; the same for the torches; a graphics card reset (the fence at all ones)
//    and another device make them anew, or none if it is Simple then. Windows counts a texture from its first use by the card on: new
//    arrays that nothing cleared are not in the count (run.ps1's mutant not_cleared).
// The helper is this program under the helper's name: it holds the bridge's handles, answers the empty set before each new one
// (dlaa_bridge.h set_exchange) and ends with the session.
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
#include <tuple>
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
using Cells = std::array<uint32_t, 3>;

constexpr std::array<uint32_t, 2> RENDER_SIZE = {3840, 2160};
constexpr Cells NONE = {};
constexpr float SIMPLE = 0.f;
constexpr float AUTO = 1.f;
constexpr float LOW = 2.f;
constexpr float MEDIUM = 3.f;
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

twattila::anti_aliasing::Settings Asked(const Page& page) {
  twattila::anti_aliasing::Settings settings = twattila::feature_settings::AaSettings(page.upscaler);
  scene::Configure(scene::SettingsOf(page.rays, page.upscaler, 0.f), &settings);
  return settings;
}
Cells CellsOf(const Page& page) { return Asked(page).volume_cells; }

void Rules() {
  const Cells ultra = bridge_api::VolumeCells(bridge_api::RT_VOLUME_ULTRA, RENDER_SIZE[0], RENDER_SIZE[1]);
  const auto row = [](const char* what, const Page& page, const Cells& wanted) {
    const Cells cells = CellsOf(page);
    Check(cells == wanted, std::format("1 {}: {} x {} x {} cells", what, cells[0], cells[1], cells[2]));
  };
  // The sun's own arrays: one store or the other, never both, and none without the sun's rays.
  const auto sun_row = [](const char* what, const Page& page, bool wanted) {
    const auto asked = Asked(page);
    Check(asked.volume_sun == wanted && (!wanted || asked.volume_cells == NONE), std::format("1 the sun's own arrays, {}: {}", what, asked.volume_sun ? "asked" : "not asked"));
  };
  row("Ultra, the game's torches", {}, ultra);
  row("Ultra, Path-Traced Torch Light at Game's Look", Page::Paths(1.f), ultra);
  row("Torch Light at Real", Page::Paths(REAL), ultra);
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
  sun_row("before the first trace: its cells need no traced size, but Smoke Light's are to come", {}, false);
  scene::internal::runtime.traced_size = RENDER_SIZE;
  sun_row("Smoke Light on", {}, false);
  sun_row("Torch Light at Real", Page::Paths(REAL), false);
  page = {};
  page.rays.smoke_light = SIMPLE;
  sun_row("Simple", page, true);
  page.rays.sun_shadows = 0.f;
  sun_row("Simple without Ray-Traced Shadows", page, false);
  scene::internal::fog_shadows_installed = true;
  page.rays.fog_shadows = 1.f;
  sun_row("Ray-Traced Fog Shadows without Ray-Traced Shadows", page, true);
  page.rays.fog_shadows = 0.f;
  scene::internal::fog_shadows_installed = false;
  page.rays.reflections = 1.f;
  for (const bool cards : {false, true}) {
    auto rays = scene::SettingsOf(page.rays, page.upscaler, 0.f);
    rays.smoke_cards = cards;  // SmokeMapStrength's
    auto asked = twattila::feature_settings::AaSettings(page.upscaler);
    scene::Configure(rays, &asked);
    Check(asked.volume_sun == cards, std::format("1 the sun's own arrays, reflections without Ray-Traced Shadows, {} smoke for them", cards ? "with" : "no"));
  }
  page = {};
  page.rays.smoke_light = SIMPLE;
  page.upscaler.method = 0.f;
  sun_row("Simple without an upscaler", page, false);
  page = {};
  page.rays.local_lights = 0.f;
  sun_row("without the torches", page, true);
  scene::internal::smoke_light_installed = false;
  sun_row("a game without the smoke's shaders", page, false);
  scene::internal::smoke_light_installed = true;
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
                               {.volume_cells = Asked(page).volume_cells, .volume_sun = Asked(page).volume_sun});
  };
  const Cells ultra = bridge_api::VolumeCells(bridge_api::RT_VOLUME_ULTRA, RENDER_SIZE[0], RENDER_SIZE[1]);
  const auto made = [&](const Device& device, const Cells& cells = bridge_api::VolumeCells(bridge_api::RT_VOLUME_ULTRA, RENDER_SIZE[0], RENDER_SIZE[1])) {
    bool all = true;
    for (size_t set = 0; set < 2; ++set) {
      for (const auto& [texture, handle] : {std::pair{&bridge.rt_volume_light[set], bridge.shared->rt_volume_light[set]},
                                            std::pair{&bridge.rt_volume_age[set], bridge.shared->rt_volume_age[set]},
                                            std::pair{&bridge.rt_volume_all[set], bridge.shared->rt_volume_all[set]},
                                            std::pair{&bridge.rt_volume_torches[set], bridge.shared->rt_volume_torches[set]}}) {
        if (!texture->texture || handle == 0) return false;
        D3D11_TEXTURE2D_DESC desc = {};
        texture->texture->GetDesc(&desc);
        ComPtr<ID3D11Device> owner;
        texture->texture->GetDevice(owner.GetAddressOf());
        const Cells wanted = (texture == &bridge.rt_volume_torches[set]) ? Cells{bridge_api::RT_SMOKE_TABLE_WIDTH, bridge_api::RT_SMOKE_TABLE_HEIGHT, 1} : cells;
        const DXGI_FORMAT format = (texture == &bridge.rt_volume_light[set]) ? DXGI_FORMAT_R16G16B16A16_FLOAT
                                   : (texture == &bridge.rt_volume_all[set]) ? DXGI_FORMAT_R16G16_FLOAT
                                                                             : desc.Format;
        all = all && Cells{desc.Width, desc.Height, desc.ArraySize} == wanted && desc.Format == format && owner == device.device;
      }
    }
    return all;
  };
  const auto none = [&] {
    bool all = true;
    for (size_t set = 0; set < 2; ++set) {
      all = all && !bridge.rt_volume_light[set].texture && !bridge.rt_volume_age[set].texture && !bridge.rt_volume_all[set].texture && !bridge.rt_volume_torches[set].texture
            && bridge.shared->rt_volume_light[set] == 0 && bridge.shared->rt_volume_age[set] == 0 && bridge.shared->rt_volume_all[set] == 0 && bridge.shared->rt_volume_torches[set] == 0;
    }
    return all;
  };
  // The sun's own: the light's two arrays in two channels and their age, nothing else.
  const auto sun_made = [&](const Device& device) {
    const Cells cells = bridge_api::VolumeCells(bridge_api::RT_VOLUME_MEDIUM, 64, 36);  // of the set's own size
    bool all = true;
    for (size_t set = 0; set < 2; ++set) {
      if (!bridge.rt_volume_light[set].texture || !bridge.rt_volume_age[set].texture) return false;
      D3D11_TEXTURE2D_DESC desc = {};
      bridge.rt_volume_light[set].texture->GetDesc(&desc);
      D3D11_TEXTURE2D_DESC age = {};
      bridge.rt_volume_age[set].texture->GetDesc(&age);
      ComPtr<ID3D11Device> owner;
      bridge.rt_volume_light[set].texture->GetDevice(owner.GetAddressOf());
      all = all && Cells{desc.Width, desc.Height, desc.ArraySize} == cells && desc.Format == DXGI_FORMAT_R16G16_FLOAT && age.Format == DXGI_FORMAT_R8_UNORM
            && Cells{age.Width, age.Height, age.ArraySize} == cells && owner == device.device && bridge.shared->rt_volume_light[set] != 0 && bridge.shared->rt_volume_age[set] != 0
            && !bridge.rt_volume_all[set].texture && !bridge.rt_volume_torches[set].texture && bridge.shared->rt_volume_all[set] == 0 && bridge.shared->rt_volume_torches[set] == 0;
    }
    return all;
  };
  const Page looks = Page::Paths(1.f);
  const Page real = Page::Paths(REAL);
  Page off = looks;
  off.rays.smoke_light = SIMPLE;
  off.rays.sun_shadows = 0.f;  // so that nothing of the store is left; with them: below
  Page no_torches = looks;
  no_torches.rays.local_lights = 0.f;
  no_torches.rays.sun_shadows = 0.f;

  Check(frame(game, off) && none(), "2 a start at Simple: none");
  const uint64_t without = game.Memory();
  Check(frame(game, looks) && made(game), std::format("2 Game's Look: six arrays, {} x {} x {}, and two tables", ultra[0], ultra[1], ultra[2]));
  const uint64_t with = game.Memory();
  const uint32_t generation = bridge.shared->generation;
  ID3D11Texture2D* const kept = bridge.rt_volume_light[0].texture.Get();
  Check(frame(game, looks) && bridge.shared->generation == generation && bridge.rt_volume_light[0].texture.Get() == kept, "2 the next frame keeps them");
  Check(frame(game, real) && made(game) && bridge.shared->generation == generation && bridge.rt_volume_light[0].texture.Get() == kept, "2 switched to Real: the same arrays");
  Check(frame(game, off) && none() && bridge.shared->generation != generation, "2 switched to Simple: given back");
  const uint64_t given_back = game.Memory();
  constexpr uint64_t PROMISED_MB = 1229;  // 1.2 GB, the row's tooltip and README
  const uint64_t texels_mb = (((uint64_t{ultra[0]} * ultra[1] * ultra[2] * (8 + 1 + 4)) + (uint64_t{bridge_api::RT_SMOKE_TABLE_WIDTH} * bridge_api::RT_SMOKE_TABLE_HEIGHT * 16)) * 2) >> 20;
  Check(with >= without + texels_mb && with <= without + PROMISED_MB && given_back <= without + 8,
        std::format("2 video memory: {} MB at Simple, {} MB at Game's Look (+{}; the texels alone are {}), {} MB back at Simple", without, with, with - without, texels_mb, given_back));
  Check(frame(game, real) && made(game), "2 Real: made again");
  Check(frame(game, no_torches) && none(), "2 the torches switched off: given back");
  Check(frame(game, looks) && made(game), "2 the torches on again: made again");
  Page picked = looks;
  picked.rays.smoke_light = AUTO;
  Check(frame(game, picked) && sun_made(game), "2 Auto before the helper's word, with Ray-Traced Shadows: the sun's own arrays alone, as at Simple");
  picked.rays.sun_shadows = 0.f;
  Check(frame(game, picked) && none(), "2 Auto before the helper's word: none");
  picked.rays.sun_shadows = looks.rays.sun_shadows;
  bridge.shared->rt_volume_auto = bridge_api::RT_VOLUME_ULTRA;
  Check(frame(game, picked) && made(game), "2 Auto once the helper said Ultra: made");

  // Low and Medium have the same cells across and down, not the same slices.
  for (const auto& [asked, quality, name] : {std::tuple{LOW, bridge_api::RT_VOLUME_LOW, "Low"}, std::tuple{MEDIUM, bridge_api::RT_VOLUME_MEDIUM, "Medium"},
                                             std::tuple{LOW, bridge_api::RT_VOLUME_LOW, "Low again"}}) {
    picked.rays.smoke_light = asked;
    const Cells cells = bridge_api::VolumeCells(quality, RENDER_SIZE[0], RENDER_SIZE[1]);
    Check(frame(game, picked) && made(game, cells), std::format("2 {}: made anew, {} x {} x {}", name, cells[0], cells[1], cells[2]));
  }

  // The sun's own arrays: Simple with Ray-Traced Shadows, at either torch light, and what does not make them anew.
  Page simple = real;
  simple.rays.smoke_light = SIMPLE;
  Check(frame(game, simple) && sun_made(game), "2 Simple with Ray-Traced Shadows, at Real: the sun's own arrays alone");
  const uint32_t sun_generation = bridge.shared->generation;
  scene::internal::runtime.traced_size = {1920, 1080};
  simple = looks;
  simple.rays.smoke_light = SIMPLE;
  Check(frame(game, simple) && sun_made(game) && bridge.shared->generation == sun_generation, "2 Simple at another step of the upscaler: the same set");
  scene::internal::runtime.traced_size = RENDER_SIZE;
  picked.rays.smoke_light = LOW;
  Check(frame(game, picked) && made(game, bridge_api::VolumeCells(bridge_api::RT_VOLUME_LOW, RENDER_SIZE[0], RENDER_SIZE[1])), "2 Low: the torches' arrays");
  Check(frame(game, simple) && sun_made(game), "2 Simple again: the sun's own");
  simple.rays.sun_shadows = 0.f;
  Check(frame(game, simple) && none(), "2 Ray-Traced Shadows switched off: given back");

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
  Check(frame(game, off) && none() && reset() && frame(game, off) && none(), "2 a reset at Simple: none");
  Check(frame(game, looks) && made(game), "2 Ultra after it: made");
  const Device second;
  Check(frame(second, looks) && made(second), "2 another device: made on that one");
  Check(frame(second, off) && none() && frame(second, looks) && made(second), "2 switched there: given back, made again");
  bridge_api::Shutdown();
}

}  // namespace

int main(int argc, char** argv) {
  if (argc > 1 && std::strcmp(argv[1], "rules") != 0) {
    // The helper: ended by the session's end or with the game.
    const auto game_process = static_cast<DWORD>(std::strtoul(argv[1], nullptr, 10));
    const std::wstring name = std::format(L"Local\\RenoDX_TW_DLAA_{}", game_process);
    const std::array<HANDLE, 2> request_or_end = {OpenEventW(SYNCHRONIZE, FALSE, (name + L"_request").c_str()), OpenProcess(SYNCHRONIZE, FALSE, game_process)};
    const HANDLE done = OpenEventW(EVENT_MODIFY_STATE, FALSE, (name + L"_done").c_str());
    const HANDLE mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name.c_str());
    if (request_or_end[0] == nullptr || request_or_end[1] == nullptr || done == nullptr || mapping == nullptr) return 1;
    auto* const shared = static_cast<bridge_api::Shared*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(bridge_api::Shared)));
    if (shared == nullptr) return 1;
    while (WaitForMultipleObjects(2, request_or_end.data(), FALSE, INFINITE) == WAIT_OBJECT_0) {
      shared->evaluated = 0;
      shared->done_value = shared->value;
      SetEvent(done);
    }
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
