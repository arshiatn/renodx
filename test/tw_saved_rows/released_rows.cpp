// The rows a player of Attila v2.0 to v2.5.7 has saved, through the clears of rt_scene.hpp AppendSettings and settings_pages.hpp
// ClearSavedSunSoftness and ClearSavedOwnReflections, the real page (graphics_page.hpp Apply) and the settings' own load, over a fake ReShade.ini in this
// process. Every released default and the released RT/PT preset's values go to this version's defaults, once, in all three presets;
// any other value, and the same value chosen after the update, stays, but a step that is gone goes to the default at every start. TRACED_GI_FORM: the 64-bit Attila, whose Light Bounce Range in
// metres has no row any more: whatever is saved there, its rays start at the Range row's "No limit"; without it 50 m is the default and
// a player's own 30 m stays. The gone rows: what a player saved under a key without a row in the 64-bit Attila acts nowhere, in no preset;
// every other game still has the row and the player's value. run.ps1's controls: those rows back, and the start value of one of them;
// and the smoke quality's second clear left out and Reflection Reuse's test turned round, each must fail. The exit code is the failures' count.
#define ImTextureID ImU64
#if defined(TRACED_GI_FORM)
#define TWATTILA_HIT_MATERIALS
#define RENODX_TW_TRACED_GI_FORM
#define RT_LIGHT_LIST 1
#endif

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include "src/games/twattila/graphics_page.hpp"
#include "src/games/twattila/lighting_settings.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "src/games/twattila/shared.h"

namespace feature = twattila::feature_settings;
namespace page = twattila::graphics_page;
namespace settings = renodx::utils::settings;

static std::map<std::pair<std::string, std::string>, std::string> config;

extern "C" {
__declspec(dllexport) extern const char* const NAME = "Released rows test";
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

static feature::SssSliders* started_shadows = nullptr;  // the last start's
static twattila::rt_scene::Sliders* started_rays = nullptr;

// What the last start's rays ask for with DLSS, path tracing and reflections on.
static twattila::rt_scene::Settings AskedOfRays() {
  twattila::rt_scene::Sliders rays = *started_rays;
  rays.light_bounce = 2.f;
  rays.reflections = 1.f;
  rays.water_reflections = 1.f;
  feature::AaSliders sliders;
  sliders.method = 5.f;
  return twattila::rt_scene::SettingsOf(rays, sliders, 1.f);
}

// One start of the add-on. The rows keep pointers into what is made here: it stays until the process ends.
static twattila::rt_scene::Sliders* Start() {
  auto& sliders = *new feature::AaSliders{};
  auto& shadows = *new feature::SssSliders{};
  started_shadows = &shadows;
  auto& rays = *new twattila::rt_scene::Sliders{};
  started_rays = &rays;
  auto* const others = new float[3]{1.f, 1.f, 0.f};
  auto* const rows = new std::vector<settings::Setting*>;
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
#if defined(TRACED_GI_FORM)
  bindings.unified = true;  // as its add-on
#endif
  page::Apply(rows, bindings);
  settings::settings = rows;
  settings::LoadGlobalSettings();
  return &rays;
}

struct Row {
  const char* key;
  std::vector<float> released;  // the released defaults and the released RT/PT preset's values
  float now;                    // this version's default
  float own;                    // a value only a player sets
  bool gone = false;            // the released step is no step any more: saved again, it is the default again
};

int main() {
  int failures = 0;
  const auto check = [&failures](bool passed, const std::string& what) {
    std::printf("%s: %s\n", (passed ? "PASS" : "FAIL"), what.c_str());
    failures += (passed ? 0 : 1);
  };
  const std::vector<Row> rows = {
#if !defined(TRACED_GI_FORM)
      {.key = "RayTracedLightBounceRange", .released = {10.f}, .now = 50.f, .own = 30.f},
#endif
      {.key = "RayTracedShadowSoftness", .released = {0.5f, 0.75f}, .now = 0.2666f, .own = 1.5f},
      {.key = "RayTracedSmokeQuality", .released = {1.f, 2.f}, .now = 0.f, .own = 4.f},
      {.key = "RayTracedLightBounceRays", .released = {4.f}, .now = 1.f, .own = 2.f},
      {.key = "RayTracedLightBounceResolution", .released = {1.f}, .now = 0.f, .own = 2.f},
      {.key = "PathTracingBounces", .released = {2.f}, .now = 1.f, .own = 1.f},  // the row ends at 4
      {.key = "RayTracedReflectionReuse", .released = {2.f}, .now = 0.f, .own = 1.f, .gone = true},
  };
  const std::string global = settings::global_name;
  const std::array<std::string, 3> presets = {global + "-preset1", global + "-preset2", global + "-preset3"};
  const auto save = [&](size_t preset, const char* key, float value) { reshade::set_config_value(nullptr, presets[preset].c_str(), key, value); };
  const auto stands = [&](size_t preset, const char* key, float value) {
    settings::LoadSettings(presets[preset]);
    const auto* row = settings::FindSetting(key);
    return row != nullptr && row->GetValue() == value;
  };
  for (const Row& row : rows) {
    const std::string key = std::string(row.key) + " ";
    for (const float released : row.released) {
      config.clear();
      // The second preset is the player's own.
      save(0, row.key, released);
      save(1, row.key, row.own);
      save(2, row.key, released);
      Start();
      check(stands(0, row.key, row.now) && stands(2, row.key, row.now), key + std::to_string(released) + ": this version's default");
      check(stands(1, row.key, row.own), key + std::to_string(row.own) + ": the player's own stays");
      save(0, row.key, released);
      Start();
      check(stands(0, row.key, row.gone ? row.now : released), key + std::to_string(released) + (row.gone ? ", saved by an older build after the update: the default again" : ", chosen after the update: stays"));
    }
  }
  // Ray Reconstruction, saved in the released list (Off, NVIDIA's, D, E, F): Off, the old default, goes on, F stays F; an Off chosen after
  // the update stays.
  for (const auto& [released, now] : {std::pair{0.f, 1.f}, std::pair{1.f, 1.f}, std::pair{2.f, 1.f}, std::pair{3.f, 1.f}, std::pair{4.f, 2.f}}) {
    config.clear();
    save(0, "AntiAliasingRayReconstruction", released);
    save(2, "AntiAliasingRayReconstruction", released);
    Start();
    check(stands(0, "AntiAliasingRayReconstruction", now) && stands(1, "AntiAliasingRayReconstruction", 1.f) && stands(2, "AntiAliasingRayReconstruction", now),
          "AntiAliasingRayReconstruction " + std::to_string(released) + " -> " + std::to_string(now));
    save(0, "AntiAliasingRayReconstruction", 0.f);
    Start();
    check(stands(0, "AntiAliasingRayReconstruction", 0.f), "AntiAliasingRayReconstruction Off, chosen after the update: stays");
  }
  // Balanced ReSTIR Light in a file of the version before (its own three clears done): Off, the older reuse (R-3741), goes to the default, Basic and
  // Ray Traced keep their numbers and names; the start behind that changes nothing.
  {
    constexpr const char* BALANCED = "RayTracedReuseBalanced";
    config.clear();
    config[{global, "RayTracingRowsRevision"}] = "3";
    for (size_t preset = 0; preset < presets.size(); ++preset) save(preset, BALANCED, static_cast<float>(preset));
    std::map<std::pair<std::string, std::string>, std::string> after_first;
    for (const char* start : {"the first start", "the second"}) {
      Start();
      for (const auto& [preset, now, name] : {std::tuple{0, 2.f, "Ray Traced"}, std::tuple{1, 1.f, "Basic"}, std::tuple{2, 2.f, "Ray Traced"}}) {
        settings::LoadSettings(presets[preset]);
        const auto* row = settings::FindSetting(BALANCED);
        const auto shown = static_cast<size_t>(row->GetValue());
        const std::string label = shown < row->labels.size() ? row->labels[shown] : "no label";
        check(row->GetValue() == now && label == name,
              std::string(BALANCED) + " " + std::to_string(preset) + ", " + start + ": " + std::to_string(shown) + " \"" + label + "\", want \"" + name + "\"");
      }
      if (after_first.empty()) after_first = config;
    }
    check(config == after_first, std::string(BALANCED) + ": the second start leaves the file as it is");
  }
#if defined(TRACED_GI_FORM)
  for (const float saved : {10.f, 50.f, 200.f, 1000.f}) {
    config.clear();
    save(0, "RayTracedLightBounceRange", saved);
    const auto* const rays = Start();
    check(stands(0, "PathTracedUnifiedRange", 0.f) && settings::FindSetting("RayTracedLightBounceRange") == nullptr
              && twattila::rt_scene::SettingsOf(*rays, {}, 1.f).light_bounce_range == 1.0e6f,
          "RayTracedLightBounceRange " + std::to_string(saved) + ": the rays start at No limit");
  }
#endif
  // The gone rows, each with a value only a player sets, in all three presets.
#if defined(TRACED_GI_FORM)
  constexpr float ON_THERE = 1.f;
#else
  constexpr float ON_THERE = 0.f;  // on by default there: the player's own is Off
#endif
  struct GoneRow {
    const char* key;
    float saved;
    bool (*acts)();  // the saved value, or a start value of its own, reaches the settings
  };
  for (const GoneRow& row : {
           GoneRow{"ScreenSpaceShadowsMirrorEdges", 1.f, [] { return feature::SssSettings(*started_shadows).mirror_edges; }},
           GoneRow{"ScreenSpaceShadowsBannerLight", 1.f, [] { return feature::SssSettings(*started_shadows).thin_light != 0.f; }},
           GoneRow{"ScreenSpaceShadowsColoured", ON_THERE, [] { return feature::SssSettings(*started_shadows).coloured; }},
           GoneRow{"RayTracedWaterSoft", ON_THERE, [] { return AskedOfRays().water_soft; }},
           GoneRow{"RayTracedPathShortRange", 1.f, [] { return AskedOfRays().path_short_range; }},
           GoneRow{"RayTracedGrassShadowRange", 100.f, [] { return AskedOfRays().grass_shadow_range != AskedOfRays().grass_range; }},
           GoneRow{"RayTracedSpecularOcclusion", 1.f, [] { return AskedOfRays().specular_occlusion; }},
       }) {
    config.clear();
    for (size_t preset = 0; preset < presets.size(); ++preset) save(preset, row.key, row.saved);
    Start();
    bool as_expected = true;
    for (size_t preset = 0; preset < presets.size(); ++preset) {
      const bool is_read = stands(preset, row.key, row.saved);
#if defined(TRACED_GI_FORM)
      as_expected = as_expected && !is_read && settings::FindSetting(row.key) == nullptr && !row.acts();
#else
      as_expected = as_expected && is_read && row.acts() == (row.saved != 0.f);
#endif
    }
#if defined(TRACED_GI_FORM)
    check(as_expected, std::string(row.key) + " is gone: a saved value acts in no preset");
#else
    check(as_expected, std::string(row.key) + " stays in the other games, with the saved value");
#endif
  }
  // Exact Depth Samples, a row of the lighting's list.
  {
    config.clear();
    for (size_t preset = 0; preset < presets.size(); ++preset) save(preset, "ssao_exact_depth", 1.f);
    auto* const data = new ShaderInjectData{};
    auto* const rows = new std::vector<settings::Setting*>;
    twattila::lighting_settings::Append(rows, data);
    settings::settings = rows;
    settings::LoadSettings(presets[0]);
#if defined(TRACED_GI_FORM)
    check(settings::FindSetting("ssao_exact_depth") == nullptr && data->ssao_exact_depth == 0.f, "ssao_exact_depth is gone: a saved value acts in no preset");
#else
    check(settings::FindSetting("ssao_exact_depth") != nullptr && data->ssao_exact_depth == 1.f, "ssao_exact_depth stays in the other games, with the saved value");
#endif
  }
  // Gone in every game.
  for (const GoneRow& row : {
           GoneRow{"RayTracedGrassShadowFix", 1.f, [] { return false; }},  // the add-on always asks for the nearest blade
           GoneRow{"RayTracedPathSkyApart", 1.f, [] { return false; }},    // ReSTIR GI is RTXDI's alone: no setting reads these four
           GoneRow{"RayTracedReuseLean", 0.f, [] { return false; }},
           GoneRow{"RayTracedReuseNear", 0.f, [] { return false; }},
           GoneRow{"RayTracedBounceHistory", 2.f, [] { return false; }},
           GoneRow{"RayTracedSheetsUnselfed", 0.f, [] { return false; }},  // Smooth Banner Shadows (R-3599): cloth shades itself as every surface
       }) {
    config.clear();
    save(0, row.key, row.saved);
    Start();
    settings::LoadSettings(presets[0]);
    check(settings::FindSetting(row.key) == nullptr && !row.acts(), std::string(row.key) + " left every game: a saved value does not act");
  }
  // Balanced ReSTIR Light lost its Off (0): back to Ray Traced, saved again by an older build too; the two other steps keep their saved numbers.
  // In a released file (no RayTracingRowsRevision) Off and Basic were defaults of their time, no choice: the older clears take them.
  struct SavedBalance {
    int rows_revision;  // 0: none
    float saved;
    float now;
  };
  for (const auto& [rows_revision, saved, now] : {SavedBalance{4, 0.f, 2.f}, SavedBalance{4, 1.f, 1.f}, SavedBalance{4, 2.f, 2.f},
                                                  SavedBalance{0, 0.f, 2.f}, SavedBalance{0, 1.f, 2.f}, SavedBalance{0, 2.f, 2.f}}) {
    config.clear();
    if (rows_revision != 0) reshade::set_config_value(nullptr, global.c_str(), "RayTracingRowsRevision", rows_revision);
    bool as_expected = true;
    for (int start = 0; start < 2; ++start) {
      for (size_t preset = 0; (start == 0 || saved == 0.f) && preset < presets.size(); ++preset) save(preset, "RayTracedReuseBalanced", saved);
      Start();
      for (size_t preset = 0; preset < presets.size(); ++preset) {
        as_expected = as_expected && stands(preset, "RayTracedReuseBalanced", now) && static_cast<size_t>(now) < settings::FindSetting("RayTracedReuseBalanced")->labels.size();
      }
    }
    check(as_expected, "RayTracedReuseBalanced " + std::to_string(saved) + " -> " + std::to_string(now) + ", at the second start too" + (rows_revision == 0 ? ", a released file" : ""));
  }
  // Ray-Traced AO Rate: the 64-bit Attila's row lost its middle place, Quarter; what the rays read (0, 1 or 2) stands behind its two places.
  const std::string rate = "RayTracedAOQuarter ";
  const auto rate_is = [&](int place, float value) {
    const auto* const row = settings::FindSetting("RayTracedAOQuarter");
    return row->value_as_int == place && static_cast<size_t>(place) < row->labels.size() && *row->binding == value;
  };
#if defined(TRACED_GI_FORM)
  struct SavedRate {
    float saved;  // below 0: none
    int place;
    float value;
  };
  for (const auto& [saved, place, value] : {SavedRate{0.f, 0, 0.f}, SavedRate{1.f, 1, 2.f}, SavedRate{2.f, 1, 2.f}, SavedRate{-1.f, 1, 2.f}}) {
    config.clear();
    for (size_t preset = 0; saved >= 0.f && preset < presets.size(); ++preset) save(preset, "RayTracedAOQuarter", saved);
    Start();
    bool as_expected = true;
    for (const std::string& preset : presets) {
      settings::LoadSettings(preset);
      const auto asked = AskedOfRays();
      as_expected = as_expected && rate_is(place, value) && asked.ambient_half == (value == 2.f) && !asked.ambient_quarter;
    }
    check(as_expected && settings::FindSetting("RayTracedAOQuarter")->labels.size() == 2,
          rate + (saved < 0.f ? std::string("not saved") : std::to_string(saved)) + " -> place " + std::to_string(place) + " of two");
  }
  // A button sets the default's place without holding it to the list: past the last name the page's next drawing ends the game.
  for (const char* button : {"Reset", "No RT/PT (Recommended)", "RT/PT"}) {
    config.clear();
    save(0, "RayTracedAOQuarter", 0.f);
    Start();
    settings::LoadSettings(presets[0]);
    const auto found = std::ranges::find_if(*settings::settings, [button](const settings::Setting* setting) {
      return setting->value_type == settings::SettingValueType::BUTTON && setting->label == button;
    });
    const bool started_at_every_pixel = rate_is(0, 0.f);
    if (found != settings::settings->end()) {
      (*found)->on_change();
    }
    check(started_at_every_pixel && rate_is(1, 2.f), rate + "after " + button + ": a place with a name, Half Resolution");
  }
#else
  for (const float saved : {0.f, 1.f, 2.f}) {
    config.clear();
    for (size_t preset = 0; preset < presets.size(); ++preset) save(preset, "RayTracedAOQuarter", saved);
    Start();
    check(std::ranges::all_of(presets, [&](const std::string& preset) {
            settings::LoadSettings(preset);
            return rate_is(static_cast<int>(saved), saved);
          }) && settings::FindSetting("RayTracedAOQuarter")->labels.size() == 3,
          rate + std::to_string(saved) + ": as before in the other games");
  }
#endif
  config.clear();
  const auto* const fresh = Start();
  for (const Row& row : rows) {
    check(stands(0, row.key, row.now), std::string(row.key) + ", a new player: the default");
  }
  // Light Through Leaves: NVIDIA's 38 % where the hits have materials; elsewhere the hidden switch as it was.
#if defined(TWATTILA_HIT_MATERIALS)
  constexpr float LEAVES = 38.f;
  constexpr float LEAVES_PRESET = 38.f;
#else
  constexpr float LEAVES = 0.f;
  constexpr float LEAVES_PRESET = 1.f;
#endif
  bool leaves_preset = false;
  for (const auto& [key, value] : page::RAYS_PRESET) leaves_preset = leaves_preset || (std::string(key) == "RayTracedLeafLight" && value == LEAVES_PRESET);
  check(stands(0, "RayTracedLeafLight", LEAVES) && leaves_preset, "RayTracedLeafLight: its default and the RT/PT preset's value");
  // Swaying Trees at Any Distance: the 64-bit Attila's alone, one value for a new player and the RT/PT preset.
  const auto trees_preset = std::ranges::find(page::RAYS_PRESET, std::string("RayTracedTreeSway"), &page::Values::value_type::first);
#if defined(TRACED_GI_FORM)
  check(stands(0, "RayTracedTreeSway", page::TREES_SWAY_DEFAULT) && trees_preset != page::RAYS_PRESET.end() && trees_preset->second == page::TREES_SWAY_DEFAULT
            && fresh->trees_sway == page::TREES_SWAY_DEFAULT,
        "RayTracedTreeSway, a new player and the preset: one value");
  save(0, "RayTracedTreeSway", 1.f - page::TREES_SWAY_DEFAULT);
  const auto* const other = Start();
  check(stands(0, "RayTracedTreeSway", 1.f - page::TREES_SWAY_DEFAULT)
            && twattila::rt_scene::SettingsOf(*other, {}, 1.f).trees_sway == (page::TREES_SWAY_DEFAULT == 0.f),
        "RayTracedTreeSway, the player's own: stays and reaches the rays");
#else
  check(settings::FindSetting("RayTracedTreeSway") == nullptr && trees_preset == page::RAYS_PRESET.end() && !twattila::rt_scene::SettingsOf(*fresh, {}, 1.f).trees_sway,
        "RayTracedTreeSway: not in the other games");
#endif
  std::printf(failures == 0 ? "RELEASED ROWS: ALL PASSED\n" : "RELEASED ROWS: %d FAILED\n", failures);
  return failures;
}
