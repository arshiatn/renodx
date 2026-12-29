// Rarer Objects in the Rays (on in the 64-bit Attila since revision 9) through the real page (graphics_page.hpp Apply), ClearSavedRows as addon.cpp
// calls it and the settings' own load, over a fake ReShade.ini in this process. 64-bit: a new player has it on; a saved Off or On of an older revision
// (or of none) is cleared once from all three presets, so it is on; an Off chosen after that stays; Reset and both preset buttons turn it on. 32-bit: off,
// a saved value stays, no revision is written, the buttons turn it off as before. run.ps1's controls, must fail: FAULT_NO_CLEAR (the clear left out),
// FAULT_LATE_DEFAULT (the row's default raised after the page took its defaults, as Troy, Pharaoh and Warhammer did: the buttons write 0).
// Smooth Battle Behind HUD (64-bit, R-2402): off for a new player, a saved On is kept, HUD Recomposition off takes it along but not with FSR; the page's Reset leaves it as
// the player set it, as every row of Anti-Aliasing and Upscaling (graphics_page.hpp ATTILA_TEXTS reset_tooltip, page_defaults). Its second row,
// See-Through Panels: HDR-Matched for a new player, a saved Game's Value stays, it can be set only while the first is on, Reset leaves it too.
// The exit code is the failures' count.
#define ImTextureID ImU64

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include "src/games/twattila/graphics_page.hpp"
#include "src/games/twattila/rt_scene.hpp"

namespace feature = twattila::feature_settings;
namespace page = twattila::graphics_page;
namespace settings = renodx::utils::settings;

static std::map<std::pair<std::string, std::string>, std::string> config;

extern "C" {
__declspec(dllexport) extern const char* const NAME = "Rarer rows test";
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char* section, const char* key, char* value, size_t* size) {
  const auto found = config.find({section, key});
  if (found == config.end()) return false;
  if (value == nullptr) {
    *size = found->second.size();
    return true;
  }
  if (found->second.size() >= *size) return false;
  *size = found->second.copy(value, found->second.size());
  value[*size] = '\0';
  return true;
}
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char* section, const char* key, const char* value) {
  if (value == nullptr) {
    config.erase({section, key});
  } else {
    config[{section, key}] = value;
  }
}
}

static constexpr const char* ROW = "RayTracedUntracedCasters";
static constexpr const char* REVISION = "Attila64SettingsRevision";
static constexpr std::array<const char*, 3> BUTTONS = {"Reset", "No RT/PT (Recommended)", "RT/PT"};

static float row = -1.f;
static std::vector<settings::Setting*>* rows = nullptr;
static feature::AaSliders* anti_aliasing = nullptr;

// One start of the add-on: the page made, the saved rows cleared as addon.cpp does, the first preset loaded. The rows keep pointers into what is made
// here: it stays until the process ends.
static void Start(bool attila64) {
  row = (attila64 ? 1.f : 0.f);
  auto& sliders = *new feature::AaSliders{};
  anti_aliasing = &sliders;
  auto& shadows = *new feature::SssSliders{};
  auto& rays = *new twattila::rt_scene::Sliders{};
  auto* const others = new float[3]{1.f, 1.f, 0.f};
  rows = new std::vector<settings::Setting*>;
  feature::AppendSss(rows, &shadows);
  feature::AppendAa(rows, &sliders, true, true);
  twattila::rt_scene::AppendSettings(rows, &rays, &sliders, true, true, feature::AA_SECTION, &others[1]);
  page::Bindings bindings;
  bindings.aa = &sliders;
  bindings.sss = &shadows;
  bindings.rt = &rays;
  bindings.ssao_mode = &others[0];
  bindings.light_bounce_strength = &others[1];
  bindings.ssr_hierarchical = &others[2];
  bindings.every_row = false;
  bindings.rays_untraced_casters = &row;
  bindings.hud_layer = (attila64 ? &sliders.hud_layer : nullptr);
#ifdef FAULT_LATE_DEFAULT
  row = 0.f;
#endif
  page::Apply(rows, bindings);
#ifdef FAULT_LATE_DEFAULT
  for (auto* setting : *rows) {
    if (attila64 && setting->key == ROW) {
      setting->default_value = 1.f;
    }
  }
#endif
  if (attila64) {
    page::ClearSavedRows(5, {"RayTracedSkipShadowPass"}, REVISION);
    page::ClearSavedRows(6, {"FatigueMemo"}, REVISION);
    page::ClearSavedRows(7, {"BattleHandOver"}, REVISION);
    page::ClearSavedRows(8, {"RayReconstructionBeforeToneMap"}, REVISION);
#ifndef FAULT_NO_CLEAR
    page::ClearSavedRows(9, {ROW}, REVISION);
#endif
  }
  settings::settings = rows;
  settings::LoadGlobalSettings();
  settings::LoadSettings(settings::global_name + "-preset1");
}

int main() {
  int failures = 0;
  const auto check = [&failures](bool passed, const std::string& what) {
    std::printf("%s: %s\n", (passed ? "PASS" : "FAIL"), what.c_str());
    failures += (passed ? 0 : 1);
  };
  const std::string global = settings::global_name;
  const std::array<std::string, 3> presets = {global + "-preset1", global + "-preset2", global + "-preset3"};
  const auto saved = [](const std::string& preset) {
    const auto found = config.find({preset, ROW});
    return (found == config.end() ? std::string("none") : found->second);
  };
  const auto write_ini = [&](const char* revision, const char* value) {
    config.clear();
    if (revision != nullptr) {
      config[{global, REVISION}] = revision;
    }
    if (value == nullptr) return;
    for (const auto& preset : presets) {
      config[{preset, ROW}] = value;
    }
  };
  const auto press = [&](const std::string& label) {
    const auto button = std::ranges::find_if(*rows, [&](const settings::Setting* setting) {
      return setting->label == label && setting->value_type == settings::SettingValueType::BUTTON;
    });
    check(button != rows->end(), "the button " + label);
    if (button != rows->end()) {
      (*button)->on_change();
    }
  };

  write_ini(nullptr, nullptr);
  Start(true);
  check(row == 1.f && config[{global, REVISION}] == "9", "64-bit, a new player: on, revision 9");
  for (const char* revision : {"2", "4", "8"}) {
    for (const char* value : {"0", "1"}) {
      write_ini(revision, value);
      Start(true);
      const bool gone = std::ranges::all_of(presets, [&](const std::string& preset) { return saved(preset) == "none"; });
      check(row == 1.f && gone && config[{global, REVISION}] == "9",
            std::string("64-bit, revision ") + revision + ", saved " + value + ": on, cleared in the three presets");
    }
  }
  write_ini(nullptr, "0");
  Start(true);
  check(row == 1.f, "64-bit, no revision and a saved Off: on");
  write_ini("9", "0");
  Start(true);
  check(row == 0.f && saved(presets[1]) == "0", "64-bit, Off chosen after the change stays");
  Start(true);
  check(row == 0.f, "64-bit, and at the next start");
  for (const char* button : BUTTONS) {
    settings::UpdateSetting(ROW, 0.f);
    check(row == 0.f, "64-bit, set Off");
    press(button);
    check(row == 1.f, std::string("64-bit, ") + button + " turns it on");
  }
  settings::SaveSettings(presets[0]);
  Start(true);
  check(row == 1.f && saved(presets[0]) == "1", "64-bit, saved after the button: on at the next start");

  constexpr const char* HUD_LAYER = "FrameGenerationHudLayer";
  write_ini(nullptr, nullptr);
  Start(true);
  check(anti_aliasing->hud_layer == 0.f && !feature::AaSettings(*anti_aliasing).hud_layer, "64-bit, Smooth Battle Behind HUD: off for a new player");
  settings::UpdateSetting(HUD_LAYER, 1.f);
  settings::SaveSettings(presets[0]);
  Start(true);
  check(anti_aliasing->hud_layer == 1.f && feature::AaSettings(*anti_aliasing).hud_layer, "64-bit, Smooth Battle Behind HUD: a saved On stays");
  settings::UpdateSetting("FrameGenerationHudRecomposition", 0.f);
  check(!feature::AaSettings(*anti_aliasing).hud_layer, "64-bit, Smooth Battle Behind HUD: not without HUD Recomposition");
  static twattila::dlaa_bridge::Shared with_fsr = {};
  with_fsr.fg_running = twattila::dlaa_bridge::FG_BACKEND_FSR;
  twattila::dlaa_bridge::bridge.shared = &with_fsr;
  check(feature::AaSettings(*anti_aliasing).hud_layer, "64-bit, Smooth Battle Behind HUD: with FSR also without HUD Recomposition");
  twattila::dlaa_bridge::bridge.shared = nullptr;
  press("Reset");
  check(anti_aliasing->hud_layer == 1.f && anti_aliasing->hud_recomposition == 0.f,
        "64-bit, Smooth Battle Behind HUD: Reset leaves it and HUD Recomposition as the player set them");

  constexpr const char* PANELS = "FrameGenerationHudLayerOpacity";
  const auto can_be_set = [](const char* key) {
    const auto found = std::ranges::find_if(*rows, [key](const settings::Setting* setting) { return setting->key == key; });
    return found != rows->end() && (*found)->is_enabled();
  };
  write_ini(nullptr, nullptr);
  Start(true);
  check(anti_aliasing->hud_layer_opacity == 1.f && feature::AaSettings(*anti_aliasing).hud_layer_shown && !can_be_set(PANELS),
        "64-bit, See-Through Panels: HDR-Matched for a new player, not to be set while Smooth Battle Behind HUD is off");
  settings::UpdateSetting(HUD_LAYER, 1.f);
  settings::UpdateSetting(PANELS, 0.f);
  settings::SaveSettings(presets[0]);
  Start(true);
  check(anti_aliasing->hud_layer_opacity == 0.f && !feature::AaSettings(*anti_aliasing).hud_layer_shown && can_be_set(PANELS), "64-bit, See-Through Panels: a saved Game's Value stays");
  press("Reset");
  check(anti_aliasing->hud_layer_opacity == 0.f, "64-bit, See-Through Panels: Reset leaves it as the player set it");
  settings::UpdateSetting(PANELS, 1.f);
  settings::SaveSettings(presets[0]);
  Start(true);
  check(anti_aliasing->hud_layer_opacity == 1.f && anti_aliasing->hud_layer == 1.f, "64-bit, See-Through Panels: back at HDR-Matched stays too");

  write_ini(nullptr, nullptr);
  Start(false);
  check(row == 0.f && !config.contains({global, REVISION}), "32-bit, a new player: off, no revision written");
  write_ini("8", "1");
  Start(false);
  check(row == 1.f && saved(presets[0]) == "1" && config[{global, REVISION}] == "8", "32-bit, a saved On stays, nothing cleared");
  write_ini(nullptr, "0");
  Start(false);
  check(row == 0.f && saved(presets[0]) == "0", "32-bit, a saved Off stays");
  for (const char* button : BUTTONS) {
    settings::UpdateSetting(ROW, 1.f);
    press(button);
    check(row == 0.f, std::string("32-bit, ") + button + " turns it off, as before");
  }
  std::printf(failures == 0 ? "RARER ROWS: ALL PASSED\n" : "RARER ROWS: %d FAILED\n", failures);
  return failures;
}
