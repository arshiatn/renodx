// The settings pages of Divinity: Original Sin EE (/DDIVINITY=1) and Divinity: Original Sin 2 (/DDIVINITY=2), the add-ons' own
// addon.cpp with ReShade and ImGui faked: no game, no graphics card.
// 1. Peak follows the display until the player moves it (twattila/display_peak.hpp), over simulated starts that share one
//    ReShade.ini: a first start without Windows HDR stands at 400, the next with a display of 1500 takes 1500; a player's own
//    400 stays over starts, the row's Reset gives it back; a Peak saved before the rule's key stays; a display that names 0
//    changes nothing. The planted fault: without the key (the old rule, a saved Peak alone) the second start stays at 400.
// 2. Divinity 1: each preset button switches the game's screen space reflections off and keeps Peak, Paper White and UI; the
//    characters' range row is named so, the grass' shadow row (no use in this game) is hidden, the three contrast rows name this
//    game's fit, Gamma Correction shows on an SDR output too, the credits name Detours. The planted fault: a Peak put to its
//    default by a button is caught.
// 3. Divinity 1, started with "player", "auto" or "hdr": the rows v1.05 saved. SDR stays SDR where the player chose it ("player"),
//    its light rows (hidden there, without effect) at 1; not where Output Auto had ("auto"). Both light rows of every other preset
//    come over under their new names; a row of the new version stays. "hdr": a saved HDR look on a display without Windows HDR, with
//    Output Auto, keeps its lights. run.ps1's planted fault: Output Auto's memory not asked.
#if DIVINITY == 1
#include "src/games/divinityoriginalsinenhanced/addon.cpp"
#else
#include "src/games/divinity2originalsindefinitive/addon.cpp"
#endif

#include <cstdio>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <utility>

// ReShade.ini: (section, key) -> value.
static std::map<std::pair<std::string, std::string>, std::string> ini;
static int failures = 0;
static void Check(bool good, const char* what) {
  std::printf("%s %s\n", (good ? "ok  " : "FAIL"), what);
  if (!good) ++failures;
}

extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char* section, const char* key, char* value, size_t* size) {
  const auto found = ini.find({(section != nullptr ? section : ""), (key != nullptr ? key : "")});
  if (found == ini.end()) return false;
  const std::string& text = found->second;
  if (value == nullptr) {
    *size = text.size() + 1;
    return true;
  }
  const size_t copied = std::min(text.size(), (*size > 0) ? *size - 1 : 0);
  std::memcpy(value, text.data(), copied);
  value[copied] = '\0';
  *size = copied + 1;
  return true;
}
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char* section, const char* key, const char* value) {
  ini[{(section != nullptr ? section : ""), (key != nullptr ? key : "")}] = (value != nullptr ? value : "");
}
__declspec(dllexport) void ReShadeSetConfigArray(void*, void*, const char*, const char*, const char*, size_t) {}
__declspec(dllexport) void ReShadeGetBasePath(char*, size_t* size) { *size = 0; }
}

namespace page = renodx::utils::settings;

int main([[maybe_unused]] int count, [[maybe_unused]] char** arguments) {
  // Every ImGui function does nothing and returns 0.
  static imgui_function_table no_imgui = {};
  auto** entries = reinterpret_cast<void**>(&no_imgui);
  for (size_t index = 0; index < sizeof(no_imgui) / sizeof(void*); ++index) entries[index] = reinterpret_cast<void*>(+[]() -> intptr_t { return 0; });
  imgui_function_table_instance() = &no_imgui;
#if DIVINITY == 1
  if (count > 1) {
    const bool by_auto = std::strcmp(arguments[1], "auto") == 0;
    const bool hdr = std::strcmp(arguments[1], "hdr") == 0;
    const std::string first = page::global_name + "-preset1";
    const std::string second = page::global_name + "-preset2";
    const std::string third = page::global_name + "-preset3";
    ini = {{{first, "tonemap_type"}, "0"},           {{first, "playerLightIntensity"}, "0.5"},  {{first, "playerLightRadius"}, "1.5"},
           {{second, "tonemap_type"}, "2"},          {{second, "playerLightIntensity"}, "2"},   {{second, "player_light"}, "0.25"},
           {{second, "playerLightRadius"}, "0.75"}};
    if (hdr) ini[{first, "tonemap_type"}] = "2";
    if (by_auto) ini[{page::global_name, twattila::output_encoding::PRESET_SWITCH_KEY}] = "sdr 123";
    ConfigureAddon();
    page::settings = &settings;
    const auto stands = [](const std::string& preset, float player_light, float local_light, float mode) {
      page::LoadSettings(preset);
      return page::FindSetting("player_light")->GetValue() == player_light && page::FindSetting("local_light")->GetValue() == local_light
             && page::FindSetting("rendering_mode")->GetValue() == mode;
    };
    const float new_mode = page::FindSetting("rendering_mode")->default_value;
    Check(new_mode != RENDERING_MODE_SDR, "the new version starts in HDR");
    if (by_auto || hdr) {
      Check(stands(first, 0.5f, 1.5f, new_mode), "preset 1: both lights, HDR (a saved SDR was Output Auto's)");
    } else {
      Check(stands(first, 1.f, 1.f, RENDERING_MODE_SDR), "preset 1: SDR as the player chose, the game's own lights");
    }
    if (hdr) {
      twattila::output_encoding::Decide(twattila::output_encoding::WindowsHdr{.known = true, .on = false});
      Check(stands(first, 0.5f, 1.5f, new_mode), "preset 1 after a swap chain without Windows HDR: the same, no SDR preset");
    }
    Check(stands(second, 0.25f, 0.75f, new_mode), "preset 2: the new version's own light row stays, the other comes over, HDR");
    Check(stands(third, 1.f, 1.f, new_mode), "preset 3, never saved: the defaults");
    std::printf("%s Divinity 1, v1.05's rows (%s): %d failure(s)\n", (failures == 0 ? "PASS" : "FAIL"), arguments[1], failures);
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), (failures == 0 ? 0 : 1));
  }
#endif
  ConfigureAddon();
  page::settings = &settings;

  auto* peak = page::FindSetting("peak_white_nits");
  Check(peak != nullptr && peak->default_value == 400.f, "Peak: 400 until a display names one");
  if (peak == nullptr) return 1;
  const std::string preset = page::global_name + "-preset1";
  const float max = peak->max;
  // A start of the game with `display`'s peak (none: Windows HDR off), as AttachAddon and OnInitSwapchain; the rows are saved
  // at its end, as the page saves them all at any change.
  const auto start = [&](std::optional<float> display) {
    peak->default_value = 400.f;
    peak->max = max;
    peak->can_reset = false;
    twattila::display_peak::LoadOwner();
    page::LoadSettings(preset);
    twattila::display_peak::Follow(std::nullopt);
    twattila::display_peak::Follow(display);
    const float shown = peak->GetValue();
    page::SaveSettings(preset);
    return shown;
  };
  const auto player_sets = [&](float value) {
    const float before = peak->GetValue();
    page::UpdateSetting("peak_white_nits", value);
    peak->on_change_value(before, value);
    page::SaveSettings(preset);
  };
  ini.clear();
  Check(start(std::nullopt) == 400.f, "a first start without HDR: 400");
  Check(start(1500.f) == 1500.f, "the next with HDR: the display's 1500");
  Check(start(1000.f) == 1000.f, "another display: its 1000");
  Check(start(0.f) == 1000.f, "a display that names 0: as it was");
  start(1500.f);
  player_sets(400.f);
  Check(start(1500.f) == 400.f && start(std::nullopt) == 400.f && start(1000.f) == 400.f, "the player's own 400 stays");
  Check(peak->can_reset && peak->default_value == 1000.f, "the row's Reset is the display's");
  player_sets(peak->default_value);
  Check(start(1500.f) == 1500.f, "Reset gives it back to the display");
  Check(start(12000.f) == 12000.f && peak->max == 12000.f, "a display above the row's end");
  ini.clear();
  ini[{preset, "peak_white_nits"}] = "650";
  Check(start(1500.f) == 650.f && start(1500.f) == 650.f, "a Peak an older version saved stays");
  ini.clear();
  start(std::nullopt);
  ini.erase({page::global_name, twattila::display_peak::OWNER_KEY});
  Check(start(1500.f) == 400.f, "planted fault, the old rule (no key): caught (it stays at 400)");
  // Each preset has its own Peak and its own owner. The planted fault: one owner for all (display_peak.hpp before) fails both.
  const auto choose = [](int index) {
    page::preset_index = index;
    page::LoadSettings(page::GetCurrentPresetName());
    twattila::display_peak::OnPresetChanged();
  };
  ini.clear();
  ini[{page::global_name + "-preset2", "peak_white_nits"}] = "2500";
  start(1000.f);
  choose(2);
  twattila::display_peak::Follow(1500.f);
  Check(peak->GetValue() == 2500.f, "a Peak saved in preset 2 stays at a new swap chain");
  choose(1);
  Check(peak->GetValue() == 1500.f, "preset 1 follows the display again");
  ini.clear();
  start(1000.f);
  player_sets(2500.f);
  choose(2);
  peak->on_change_value(peak->GetValue(), peak->default_value);
  choose(1);
  twattila::display_peak::Follow(1500.f);
  Check(peak->GetValue() == 2500.f, "Reset in preset 2 leaves preset 1's 2500");

#if DIVINITY == 1
  const auto kept = [&](page::Setting* button) {
    page::UpdateSettings({{"GameScreenSpaceReflections", 1.f}, {"peak_white_nits", 777.f}, {"diffuse_white_nits", 111.f}, {"graphics_white_nits", 122.f}});
    button->on_change();
    return peak->GetValue() == 777.f && page::FindSetting("diffuse_white_nits")->GetValue() == 111.f
           && page::FindSetting("graphics_white_nits")->GetValue() == 122.f;
  };
  int buttons = 0;
  for (auto* button : settings) {
    if (button->value_type != page::SettingValueType::BUTTON || button->group != "preset-line-1") continue;
    ++buttons;
    const bool good = kept(button) && page::FindSetting("GameScreenSpaceReflections")->GetValue() == 0.f;
    Check(good, (button->label + ": the game's reflections off, Peak, Paper White and UI kept").c_str());
  }
  Check(buttons == 3, "three preset buttons");
  page::Setting resetting = {.on_change = [&] { page::UpdateSetting("peak_white_nits", peak->default_value); }};
  Check(!kept(&resetting), "planted fault, a button that resets Peak: caught");

  int fitted = 0;
  bool range = false;
  bool detours = false;
  for (const auto* row : settings) {
    if (row->key.ends_with("contrast") && row->tooltip.find("1 = fitted to the game's look.") != std::string::npos) ++fitted;
    range = range || row->label == "Characters Ray Tracing Range (Experimental)";
    detours = detours || (row->section == "About" && row->label.find("Detours") != std::string::npos);
  }
  Check(fitted == 3, "three contrast rows name this game's fit");
  Check(range, "Characters Ray Tracing Range");
  Check(detours, "the credits name Detours");
  const auto* grass = page::FindSetting("RayTracedGrassShadowFix");
  Check(grass == nullptr || !grass->is_visible(), "no grass shadow row");
  shader_injection.swap_chain_encoding = static_cast<float>(twattila::output_encoding::SDR);
  const auto* gamma = page::FindSetting("gamma_correction");
  Check(gamma != nullptr && gamma->is_visible(), "Gamma Correction on an SDR output");
#endif
  std::printf("%s Divinity %d: %d failure(s)\n", (failures == 0 ? "PASS" : "FAIL"), DIVINITY, failures);
  std::fflush(stdout);
  // The add-on's own statics (hooks, threads) are not taken down in order in this process.
  TerminateProcess(GetCurrentProcess(), (failures == 0 ? 0 : 1));
}
