/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <dxgi1_6.h>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../mods/swapchain.hpp"
#include "../../utils/device_proxy.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../../utils/platform.hpp"
#include "../../utils/settings.hpp"
#include "../../utils/swapchain.hpp"

// The Output setting of the Total War addons (and Ryse's, Tales of Arise's, Expeditions: Rome's), decided for each new swap chain: a game that rebuilds its device (a GPU
// reset, a display change) gets the output its display takes then, not the one of the game's start. With follow_display the
// chain also follows its display while the game runs (Follow).
namespace twattila::output_encoding {

// The setting's values; the first three are the shaders' swap_chain_encoding too.
constexpr int HDR10 = 0;
constexpr int SCRGB = 1;
constexpr int SDR = 2;  // 10-bit, gamma 2.2
constexpr int AUTO = 3;

struct Config {
  // Null: never configured (an addon without this Output setting, as Divinity 2's on the game's own HDR10 chain with
  // device_loss): Decide and Apply leave the output as the addon set it.
  float* shader_encoding = nullptr;
  int setting = AUTO;
  // The HDR output of a setting other than SDR. Null: scRGB where chosen, else HDR10 (Auto: Encoding).
  int (*hdr_encoding)(int setting) = nullptr;
  // The game's SDR preset: a player's first start (no look rows saved yet) on a display without HDR takes it. Null: none.
  // Also what preset Off shows, with preset_off_rows, unless the add-on hands settings::Use its own function.
  void (*first_start_without_hdr)() = nullptr;
  // The Rendering Mode row's key: a start whose first preset holds no value for it is a first start.
  const char* first_start_key = "tonemapper";
  // The game's preset for HDR: Reset's where the game has an Extended mode, as a first start with HDR (ATN 12-18, R-2351),
  // else Recommended. After a first start without HDR, Auto switches between the two presets when Windows HDR comes or
  // goes, until the player changes a row (PRESET_SWITCH_KEY). Null: no switch.
  void (*recommended_preset)() = nullptr;
  // The addon's log prefix.
  const char* log_name = "[Total War]";
  // The game makes its own output chain (Divinity 2's HDR10 swap chain): Apply writes only shader_encoding, never the swap
  // chain's or the D3D11 proxy's format and colour space; Decide still runs the first start's SDR preset and Auto's switch.
  bool game_owned_output = false;
  // Follow: the game's swap chain changes its output when Windows HDR is switched or its window goes to another display.
  // False: the output is decided for each new chain only.
  bool follow_display = false;
  // The shaders' flag of an SDR output on a float chain, written as linear light. Only Follow makes one. Null: none.
  float* sdr_linear_output = nullptr;
  // The shaders' flag of the SDR dither: 1 for an SDR output on a display that takes 8 bits a colour (ours is a 10-bit or a float
  // chain, so Windows or the driver cuts it there) [mpv's d3d11_color_depth: dither by the display's bits]. Null: none.
  float* sdr_dither = nullptr;
  // The peak in nits of the display the window is on, from each settled answer with Windows HDR on. Null: not asked.
  void (*display_peak)(float nits) = nullptr;
  // The key of a Peak row the game itself keeps at the display's peak: its value is no change by the player, so Auto's preset
  // switch does not count it. Empty: every row counts.
  const char* peak_key = "";
  // The look rows the SDR preset leaves at a value of ours (a repair of the game's own fault, a smoother edge), at the game's own
  // for preset Off. A row that only repairs what our upscaler, render scale or another graphics row of ours breaks doesn't belong
  // here.
  std::vector<std::pair<std::string, float>> preset_off_rows;
};

static Config config;

// The last new swap chain's output. A new chain and the followed one's present can write it on two threads.
static std::atomic<std::optional<int>> decided;

// No look rows saved at the addon's start (the game's first preset holds no Rendering Mode).
static bool first_start = false;

// The global ini key of Auto's preset switch: "sdr rows" or "hdr rows", the preset Auto applied last, its rows as they were right
// after it kept in PRESET_ROWS_SECTION; "off": a first start with Windows HDR on, or a row changed since Auto's preset, never
// again. No key: nothing decided (a first start decides). "sdr <hash>" or "hdr <hash>" (add-ons before 12-25): the hash of every
// non-global row in place of the kept ones, taken once more.
constexpr const char* PRESET_SWITCH_KEY = "OutputAutoPreset";
constexpr const char* PRESET_ROWS_SECTION = "-auto-preset";  // after the add-on's global name

// Windows HDR for the display the game's window is on. Not known: Windows gave no answer for it.
struct WindowsHdr {
  bool known = false;
  bool on = true;
  // Known off there, and on for another active display: a game's window can still stand on another display than the one
  // it will show on when its swap chain is made.
  bool on_elsewhere = false;
  float peak_nits = 0.f;  // DisplayHdr's only
  uint32_t bits_per_color = 0;  // the display's; 0: not known
};

// Auto follows Windows HDR; where Windows does not answer it keeps what the chain before got (`earlier`), SDR without
// one (as before). A chosen HDR output only gives way when Windows HDR is known off and no active display has it on: on
// a desktop without HDR its picture is white.
inline int Encoding(int setting, const WindowsHdr& windows_hdr, std::optional<int> earlier = std::nullopt) {
  if (setting == SDR) return SDR;
  if (setting == AUTO) {
    if (!windows_hdr.known && earlier.has_value()) return *earlier;
    if (!windows_hdr.on) return SDR;
  } else if (windows_hdr.known && !windows_hdr.on && !windows_hdr.on_elsewhere) {
    return SDR;
  }
  if (config.hdr_encoding != nullptr) return config.hdr_encoding(setting);
  // ours: Auto's HDR is HDR10 in every game (ATN 12-08): frame generation takes no scRGB (an scRGB chain's frames are
  // converted to HDR10 first, or it does not generate), and one rule everywhere; scRGB only where chosen.
  return (setting == SCRGB) ? SCRGB : HDR10;
}

// With every output written. A display with Windows HDR on takes no SDR signal, whatever its bits.
inline void WriteDither(int encoding, const WindowsHdr& windows_hdr) {
  if (config.sdr_dither == nullptr) return;
  *config.sdr_dither = ((encoding == SDR && windows_hdr.known && !windows_hdr.on && windows_hdr.bits_per_color == 8) ? 1.f : 0.f);
}

// The output was written for a new chain, the followed one's or another's: Follow asks again at its next present.
static std::atomic<bool> output_rewritten = false;

inline void Apply(int encoding) {
  if (config.shader_encoding == nullptr) return;
  *config.shader_encoding = static_cast<float>(encoding);
  if (config.sdr_linear_output != nullptr) {
    *config.sdr_linear_output = 0.f;
  }
  WriteDither(encoding, {});
  output_rewritten.store(true);
  if (config.game_owned_output) return;
  if (encoding == SDR) {
    renodx::mods::swapchain::target_format = reshade::api::format::r10g10b10a2_unorm;
    renodx::mods::swapchain::target_color_space = reshade::api::color_space::srgb_nonlinear;
    // A D3D9 game's D3D11 proxy reads its own target (SetUseHDR10 sets it for the HDR outputs); unused without a proxy.
    renodx::utils::device_proxy::SetTargetFormat(renodx::mods::swapchain::target_format);
    renodx::utils::device_proxy::SetTargetColorSpace(renodx::mods::swapchain::target_color_space);
  } else {
    renodx::mods::swapchain::SetUseHDR10(encoding == HDR10);
  }
}

// Whether HDR is active on the display with the largest part of `window`. [OFFICIAL: Microsoft, "Use DirectX with Advanced
// Color on high/standard dynamic range displays" and the D3D12HDR sample's CheckDisplayHDRSupport: a new factory only where
// IsCurrent is false (or none is kept), the output by the window's overlap (GetContainingOutput is stale after a change),
// HDR = its colour space is G2084 / P2020] `factory` by std::addressof: ComPtr's own & releases it.
inline WindowsHdr DisplayHdr(HWND window, Microsoft::WRL::ComPtr<IDXGIFactory1>* factory) {
  WindowsHdr answer = {.known = false, .on = false};
  if (*factory == nullptr || (*factory)->IsCurrent() == FALSE) {
    factory->Reset();
    if (!renodx::utils::directx::Initialize()
        || FAILED(renodx::utils::directx::pCreateDXGIFactory2(0, IID_PPV_ARGS(factory->GetAddressOf())))) {
      return answer;
    }
  }
  const HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY);
  bool other_on = false;
  // Every adapter: a laptop's display can hang on another one than the game's.
  Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
  for (UINT adapter_index = 0; (*factory)->EnumAdapters1(adapter_index, adapter.ReleaseAndGetAddressOf()) == S_OK; ++adapter_index) {
    Microsoft::WRL::ComPtr<IDXGIOutput> output;
    for (UINT output_index = 0; adapter->EnumOutputs(output_index, output.ReleaseAndGetAddressOf()) == S_OK; ++output_index) {
      Microsoft::WRL::ComPtr<IDXGIOutput6> output6;
      DXGI_OUTPUT_DESC1 desc = {};
      if (FAILED(output.As(&output6)) || FAILED(output6->GetDesc1(&desc))) continue;
      const bool hdr = desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
      if (desc.Monitor == monitor) {
        answer.known = true;
        answer.on = hdr;
        answer.peak_nits = desc.MaxLuminance;
        answer.bits_per_color = desc.BitsPerColor;
      } else {
        other_on = other_on || hdr;
      }
    }
  }
  answer.on_elsewhere = answer.known && !answer.on && other_on;
  return answer;
}

// At the addon's start, before any swap chain: the display is not known yet.
inline void Configure(const Config& game_config) {
  config = game_config;
  if (config.first_start_without_hdr != nullptr) {
    float saved_mode = 0.f;
    first_start = !reshade::get_config_value(nullptr, (renodx::utils::settings::global_name + "-preset1").c_str(), config.first_start_key, saved_mode);
    // The graphics rows (rays, AO, shadows, upscaler) stay the player's (ATN 12-24).
    renodx::utils::settings::default_on_preset_off = [] {
      config.first_start_without_hdr();
      renodx::utils::settings::UpdateSettings(config.preset_off_rows);
    };
    renodx::utils::settings::preset_off_tooltip = "Off: the game's own SDR picture at Paper White. The graphics rows stay as you set them.";
  }
  Apply(Encoding(config.setting, {}));
}

// Auto's preset switch. A player whose first start had Windows HDR on is never given a preset; one whose first start
// had it off gets the SDR preset, the HDR one when Windows HDR comes on, the SDR one again when it goes, each
// once per change of Windows HDR and only while no row changed since the last. `first_answer`: the session's first.
inline void SwitchPreset(const WindowsHdr& windows_hdr, int encoding, bool first_answer) {
  if (config.setting != AUTO || config.first_start_without_hdr == nullptr || renodx::utils::settings::IsPresetOff()) return;
  const std::string state = renodx::utils::settings::ReadGlobalString(PRESET_SWITCH_KEY);
  const std::string rows_section = renodx::utils::settings::global_name + PRESET_ROWS_SECTION;
  const auto keep_rows = [&rows_section](const char* side) {
    renodx::utils::settings::SaveSettings(rows_section);
    renodx::utils::settings::WriteGlobalString(PRESET_SWITCH_KEY, std::format("{} rows", side));
  };
  // A row kept there with another value than it has now, both read as a start reads them. One that is not kept came with a newer
  // add-on: no change by the player.
  const auto row_changed = [&rows_section] {
    return std::ranges::any_of(*renodx::utils::settings::settings, [&rows_section](const renodx::utils::settings::Setting* setting) {
      if (setting->key.empty() || setting->is_global || !setting->HasNumericValue() || setting->key == config.peak_key) return false;
      if (float kept = 0.f; !reshade::get_config_value(nullptr, rows_section.c_str(), setting->key.c_str(), kept)) return false;
      renodx::utils::settings::Setting row = *setting;
      return row.ReadFromConfig(rows_section)->GetValue() != setting->GetValue();
    });
  };
  const auto hashed_state = [](const char* side) {
    uint32_t hash = 2166136261u;  // FNV-1a
    const auto add = [&hash](std::span<const std::byte> bytes) {
      for (const std::byte byte : bytes) {
        hash = (hash ^ std::to_integer<uint32_t>(byte)) * 16777619u;
      }
    };
    for (const auto* setting : *renodx::utils::settings::settings) {
      if (setting->key.empty() || setting->is_global || !setting->HasNumericValue() || setting->key == config.peak_key) continue;
      const float value = setting->GetValue();
      add(std::as_bytes(std::span(setting->key.c_str(), setting->key.size() + 1)));
      add(std::as_bytes(std::span(&value, 1)));
    }
    return std::format("{} {:08x}", side, hash);
  };
  const auto apply = [&keep_rows](void (*preset)(), const char* side) {
    preset();
    // Saved and read back as the next start reads them (clamped to each row's range): the kept rows are that start's.
    const std::string section = renodx::utils::settings::GetCurrentPresetName();
    renodx::utils::settings::SaveSettings(section);
    renodx::utils::settings::LoadSettings(section);
    keep_rows(side);
  };
  if (state.empty()) {
    // Only Windows HDR known off: without an answer the output falls to SDR for the chain, the look waits for one.
    if (first_answer && first_start && windows_hdr.known && !windows_hdr.on) {
      apply(config.first_start_without_hdr, "sdr");
      renodx::utils::log::i(config.log_name, " Output Auto: first start without Windows HDR, the SDR preset applied.");
    } else if (first_answer && first_start && windows_hdr.known) {
      renodx::utils::settings::WriteGlobalString(PRESET_SWITCH_KEY, "off");
    }
  } else if (state != "off") {
    const bool sdr_applied = state.starts_with("sdr");
    const char* const side = (sdr_applied ? "sdr" : "hdr");
    const bool rows_kept = (state == std::format("{} rows", side));
    const bool unchanged = (rows_kept ? !row_changed() : (state == hashed_state(side)));
    if (unchanged) {
      keep_rows(side);  // with the rows a newer add-on brought: the player's change of one counts from here on
    }
    if (!unchanged) {
      renodx::utils::settings::WriteGlobalString(PRESET_SWITCH_KEY, "off");
      renodx::utils::log::i(config.log_name, " Output Auto: a row changed since the automatic preset, no automatic preset again.");
    } else if (windows_hdr.known && config.recommended_preset != nullptr && sdr_applied && encoding != SDR) {
      apply(config.recommended_preset, "hdr");
      renodx::utils::log::i(config.log_name, " Output Auto: Windows HDR on since the SDR preset, the HDR preset applied.");
    } else if (windows_hdr.known && config.recommended_preset != nullptr && !sdr_applied && encoding == SDR) {
      apply(config.first_start_without_hdr, "sdr");
      renodx::utils::log::i(config.log_name, " Output Auto: Windows HDR off since the HDR preset, the SDR preset applied.");
    }
  }
}

constexpr const char* OUTPUT_NAMES[] = {"HDR10", "scRGB", "SDR"};

// A new swap chain, with what Windows says of the display its window is on.
inline void Decide(const WindowsHdr& windows_hdr) {
  if (config.shader_encoding == nullptr) return;
  const std::optional<int> earlier = decided.load();
  const int encoding = Encoding(config.setting, windows_hdr, earlier);
  Apply(encoding);
  WriteDither(encoding, windows_hdr);
  const char* windows_state = "on or unknown";
  if (windows_hdr.known && windows_hdr.on) {
    windows_state = "on";
  } else if (windows_hdr.known && windows_hdr.on_elsewhere) {
    windows_state = "off for the window's display, on for another";
  } else if (windows_hdr.known) {
    windows_state = "off";
  } else if (!windows_hdr.on) {
    windows_state = "not answered";
  }
  if (encoding == SDR && config.setting != SDR && config.setting != AUTO) {
    renodx::utils::log::w(config.log_name, " Output: Windows HDR is off for every display, SDR instead of ", OUTPUT_NAMES[config.setting],
                          " for this swap chain.");
  } else {
    renodx::utils::log::i(config.log_name, " Output: ", OUTPUT_NAMES[encoding], " (Windows HDR ", windows_state, ").");
  }
  // Follow switches it once the answers have settled.
  if (!config.follow_display) {
    SwitchPreset(windows_hdr, encoding, !earlier.has_value());
  }
  decided.store(encoding);
}

// The factory of Follow's last question, kept: IsCurrent turns false at any change of the displays after it. Only the thread
// that presents uses it: a chain can be made on another one meanwhile, and Decide has its own.
static Microsoft::WRL::ComPtr<IDXGIFactory1> display_factory;

// Follow's calls to Windows and to the chain: a test replaces them.
struct FollowCalls {
  uint64_t (*now_ms)() = [] { return static_cast<uint64_t>(GetTickCount64()); };
  HMONITOR (*monitor)(HWND window) = [](HWND window) { return MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY); };
  bool (*minimised)(HWND window) = [](HWND window) { return IsIconic(window) != FALSE; };
  bool (*window_exists)(HWND window) = [](HWND window) { return IsWindow(window) != FALSE; };
  bool (*factory_current)() = [] { return display_factory != nullptr && display_factory->IsCurrent() != FALSE; };
  WindowsHdr (*display_hdr)(HWND window, Microsoft::WRL::ComPtr<IDXGIFactory1>* factory) = &DisplayHdr;
  bool (*change_color_space)(reshade::api::swapchain* swapchain, reshade::api::color_space color_space) = &renodx::utils::swapchain::ChangeColorSpace;
};

static FollowCalls follow_calls;

// A new swap chain for `window`, before the swapchain mod reads the output.
inline void Decide(HWND window) {
  if (config.follow_display) {
    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    Decide(follow_calls.display_hdr(window, std::addressof(factory)));
    return;
  }
  const auto hdr_of = [](const DISPLAYCONFIG_PATH_INFO& path) {
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO_2 color_info_2 = {
        .header = {
            .type = DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO_2,
            .size = sizeof(color_info_2),
            .adapterId = path.targetInfo.adapterId,
            .id = path.targetInfo.id,
        },
    };
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO color_info = {
        .header = {
            .type = DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO,
            .size = sizeof(color_info),
            .adapterId = path.targetInfo.adapterId,
            .id = path.targetInfo.id,
        },
    };
    if (DisplayConfigGetDeviceInfo(&color_info_2.header) == ERROR_SUCCESS) {
      return WindowsHdr{.known = true, .on = color_info_2.highDynamicRangeUserEnabled != 0, .bits_per_color = color_info_2.bitsPerColorChannel};
    }
    if (DisplayConfigGetDeviceInfo(&color_info.header) == ERROR_SUCCESS) {  // Windows 10
      return WindowsHdr{.known = true, .on = color_info.advancedColorEnabled != 0, .bits_per_color = color_info.bitsPerColorChannel};
    }
    return WindowsHdr{.known = false, .on = false};
  };
  WindowsHdr windows_hdr;
  // No display path for the window: HDR, as before.
  if (const auto path = renodx::utils::platform::GetPathInfo(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY)); path.has_value()) {
    windows_hdr = hdr_of(*path);
    if (windows_hdr.known && !windows_hdr.on) {
      windows_hdr.on_elsewhere = std::ranges::any_of(renodx::utils::platform::GetPathInfos(), [&hdr_of](const DISPLAYCONFIG_PATH_INFO& other) {
        const WindowsHdr other_hdr = hdr_of(other);
        return other_hdr.known && other_hdr.on;
      });
    }
  }
  Decide(windows_hdr);
}

// [OURS: Microsoft asks once per change, at the present that sees it, and gives no rate for more: a display can need
// seconds to switch, and a driver whose factory never is current would cost a new factory every frame. Its event
// AdvancedColorInfoChanged needs a thread with a running DispatcherQueue, which the add-on would have to own in the game]
constexpr uint64_t FOLLOW_ASK_MS = 500;         // between two questions,
constexpr uint64_t FOLLOW_FAST_MS = 10000;      // this long after a change;
constexpr uint64_t FOLLOW_SLOW_ASK_MS = 10000;  // between two after that

// The game's chain: the first upgraded D3D11 one that presents, until it is destroyed. Not owned: compared, used only while
// it presents.
static std::atomic<reshade::api::swapchain*> followed_chain = nullptr;

// Its window, kept past the chain's end: the game makes its next chain for the same one, so a chain of another window (a
// tool's in the process) is followed only once this one is gone. Known limit: a game that goes on in a new window while its
// old one stays open is not followed there.
static std::atomic<HWND> followed_window = nullptr;

// What Follow knows of it. Only Follow uses it, on the thread that presents that chain.
struct Following {
  HMONITOR monitor = nullptr;
  bool pending = false;       // the display changed, and its answers have not settled
  uint64_t pending_ms = 0;    // for this long, the time without presents left out
  uint64_t presented_ms = 0;  // the last present
  std::optional<uint64_t> asked_ms;  // the last question
  std::optional<bool> answered_on;   // and its answer, if it had one
  std::optional<int> encoding;       // the output Follow last gave the chain
  bool factory_was_current = false;  // the kept factory, at a present after its question
  bool refusal_logged = false;  // this file's own line: ChangeColorSpace writes one at each refused try
};

static Following following;
static bool answers_settled = false;  // once in this session

// A swap chain's buffers were made, before the swapchain mod's init_swapchain (its upgraded_swapchain_desc: this chain's).
inline void OnInitSwapchain(reshade::api::swapchain* swapchain) {
  if (!config.follow_display || config.shader_encoding == nullptr || config.sdr_linear_output == nullptr) return;
  if (const auto* followed = followed_chain.load(); followed != nullptr && followed != swapchain) return;
  auto* device = swapchain->get_device();
  if (device->get_api() != reshade::api::device_api::d3d11
      || !(renodx::mods::swapchain::upgraded_swapchain_desc.has_value() || renodx::mods::swapchain::IsUpgraded(swapchain))) {
    return;
  }
  const bool float_chain = device->get_resource_desc(swapchain->get_back_buffer(0)).texture.format == reshade::api::format::r16g16b16a16_float;
  *config.sdr_linear_output = (float_chain && *config.shader_encoding == static_cast<float>(SDR)) ? 1.f : 0.f;
}

// The game's next chain is followed from its first present, at the old one's address too.
inline void OnDestroySwapchain(reshade::api::swapchain* swapchain, bool resize) {
  if (resize) return;
  followed_chain.compare_exchange_strong(swapchain, nullptr);
}

// After a present of `swapchain`: the game's own chain gets the output its window's display takes now. Its format stays
// (the game holds its buffers): Windows HDR on is HDR10 on a 10-bit chain and scRGB on a float one, whatever was chosen
// [OFFICIAL: Microsoft's D3D12HDR sample, EnsureSwapChainColorSpace: the colour space by the chain's bit depth]; off is
// SDR, on a float chain as linear light, which Windows takes to the SDR signal itself. Known limit there: ReShade's own menu
// still counts the chain as scRGB and is drawn brighter than the display's white, its bright tones clip.
inline void Follow(reshade::api::swapchain* swapchain) {
  if (!config.follow_display || config.shader_encoding == nullptr) return;
  const auto chain_format = [swapchain] {
    return swapchain->get_device()->get_resource_desc(swapchain->get_back_buffer(0)).texture.format;
  };
  const HWND window = static_cast<HWND>(swapchain->get_hwnd());
  if (reshade::api::swapchain* followed = followed_chain.load(); followed != swapchain) {
    // Not a chain of the swapchain mod's (the 8-bit fallbacks, other windows' and other APIs' chains): left alone.
    if (followed != nullptr || swapchain->get_device()->get_api() != reshade::api::device_api::d3d11
        || !renodx::mods::swapchain::IsUpgraded(swapchain)) {
      return;
    }
    if (const HWND last_window = followed_window.load();
        last_window != nullptr && last_window != window && follow_calls.window_exists(last_window)) {
      return;
    }
    if (const auto format = chain_format();
        format != reshade::api::format::r10g10b10a2_unorm && format != reshade::api::format::r16g16b16a16_float) {
      return;
    }
    if (!followed_chain.compare_exchange_strong(followed, swapchain)) return;
    followed_window.store(window);
    following = {.presented_ms = follow_calls.now_ms()};
  }

  const uint64_t now_ms = follow_calls.now_ms();
  const uint64_t since_present_ms = now_ms - std::exchange(following.presented_ms, now_ms);
  if (follow_calls.minimised(window)) return;
  const HMONITOR monitor = follow_calls.monitor(window);
  const bool factory_current = follow_calls.factory_current();
  const bool rewritten = output_rewritten.exchange(false);
  if (rewritten) {
    following.asked_ms.reset();  // the frame drawn next may have another chain's output: at once
  }
  if (rewritten || monitor != following.monitor || (following.factory_was_current && !factory_current)) {
    following.monitor = monitor;
    following.pending = true;
    following.pending_ms = 0;
    following.answered_on.reset();
    following.refusal_logged = false;
  } else {
    following.pending_ms += std::min(since_present_ms, FOLLOW_ASK_MS);
  }
  following.factory_was_current = factory_current;
  if (!following.pending) return;
  if (following.asked_ms.has_value()
      && now_ms - *following.asked_ms < (following.pending_ms < FOLLOW_FAST_MS ? FOLLOW_ASK_MS : FOLLOW_SLOW_ASK_MS)) {
    return;
  }
  following.asked_ms = now_ms;

  const auto format = chain_format();
  const bool float_chain = format == reshade::api::format::r16g16b16a16_float;
  WindowsHdr answer = follow_calls.display_hdr(window, std::addressof(display_factory));
  // Everything a new chain's Decide writes, for this chain.
  const auto show = [format, float_chain, &answer](int encoding, reshade::api::color_space color_space) {
    *config.shader_encoding = static_cast<float>(encoding);
    WriteDither(encoding, answer);
    if (config.sdr_linear_output != nullptr) {
      *config.sdr_linear_output = (float_chain && encoding == SDR) ? 1.f : 0.f;
    }
    renodx::mods::swapchain::target_format = format;
    renodx::mods::swapchain::target_color_space = color_space;  // a resize of the chain sets it again
    decided.store(encoding);
    following.encoding = encoding;
  };
  // The chain's own: SetColorSpace1 can have been refused when it was made.
  const auto chain_color_space = swapchain->get_color_space();
  // The picture for that colour space, on a 10-bit chain (a float one always has scRGB's).
  const int chain_encoding = (chain_color_space == reshade::api::color_space::hdr10_st2084 ? HDR10 : SDR);
  if (!answer.known) {
    following.answered_on.reset();
    if (following.encoding.has_value()) {
      show(*following.encoding, chain_color_space);
    } else if (!float_chain) {
      show(chain_encoding, chain_color_space);
    }
    return;
  }
  // The window is where it shows now: another display's HDR counts for a new chain only (Decide).
  answer.on_elsewhere = false;
  int encoding = Encoding(config.setting, answer);
  if (encoding != SDR) {
    encoding = (float_chain ? SCRGB : HDR10);
  }
  auto color_space = reshade::api::color_space::extended_srgb_linear;
  if (!float_chain) {
    color_space = (encoding == SDR ? reshade::api::color_space::srgb_nonlinear : reshade::api::color_space::hdr10_st2084);
  }
  const char* listed = "not asked";
  if (color_space != chain_color_space) {
    // [OFFICIAL: CheckColorSpaceSupport, then SetColorSpace1, as D3D12HDR] A chain can often show a colour space that
    // the check does not list (Microsoft, CheckColorSpaceSupport): with Windows HDR on there, SetColorSpace1 decides.
    const bool is_listed = swapchain->check_color_space_support(color_space);
    listed = (is_listed ? "yes" : "no");
    if (!(is_listed || answer.on) || !follow_calls.change_color_space(swapchain, color_space)) {
      following.answered_on.reset();
      show(chain_encoding, chain_color_space);  // meanwhile; never a float chain
      if (!std::exchange(following.refusal_logged, true)) {
        renodx::utils::log::w(config.log_name, " Output: ", OUTPUT_NAMES[encoding], " refused for the running swap chain (Windows HDR ",
                              (answer.on ? "on" : "off"), " for the game's display, color space listed: ", listed, "), asked again.");
      }
      return;
    }
  }
  const bool changed = color_space != chain_color_space || *config.shader_encoding != static_cast<float>(encoding);
  show(encoding, color_space);
  if (changed) {
    renodx::utils::log::i(config.log_name, " Output now ", OUTPUT_NAMES[encoding], (float_chain ? " on a 16-bit chain" : ""), " (Windows HDR ",
                          (answer.on ? "on" : "off"), " for the game's display, color space listed: ", listed, ").");
  }

  const bool same_again = following.answered_on == answer.on;
  following.answered_on = answer.on;
  if (!same_again || !follow_calls.factory_current()) return;  // asked again: the display can have changed during the question
  following.pending = false;
  following.factory_was_current = true;
  if (config.display_peak != nullptr && answer.on && answer.peak_nits > 0.f) {
    config.display_peak(answer.peak_nits);
  }
  SwitchPreset(answer, encoding, !std::exchange(answers_settled, true));
}

// The kept factory goes with the add-on.
inline void Uninstall() {
  followed_chain.store(nullptr);
  followed_window.store(nullptr);
  following = {};
  display_factory.Reset();
}

}  // namespace twattila::output_encoding
