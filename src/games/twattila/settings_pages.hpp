/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "../../utils/settings.hpp"
#include "./credits.hpp"

// Settings Mode's pages, their section names and colours, and the page's small rows (notes, More Options): every Total
// War addon's. Apart from feature_settings.hpp, lighting_settings.hpp and graphics_page.hpp (which include them), so an
// addon without Attila's anti-aliasing or Light Bounce shaders (Shogun 2, Ryse) has them too.

// The ambient occlusion's and Global Illumination's sections (lighting_settings.hpp's rows).
namespace twattila::lighting_settings {

constexpr const char* AO_SECTION = "Ambient Occlusion (GT-VBAO, Experimental, needs in-game SSAO)";
constexpr const char* GI_SECTION = "Global Illumination (GT-VBGI, Experimental, no in-game SSAO needed)";
constexpr uint32_t AO_TINT = 0x7FBFFF;
constexpr uint32_t GI_TINT = 0xFFB86B;

}  // namespace twattila::lighting_settings

namespace twattila::feature_settings {

inline const std::string SSS_SECTION = "Screen-Space Shadows (Bend Studio, Experimental, needs in-game shadows)";
inline const std::string AA_SECTION = "Anti-Aliasing (Experimental, in-game AA off)";
inline const std::string GRAPHICS_SECTION = "Graphics (Experimental)";
constexpr uint32_t SSS_TINT = 0xC08CFF;
constexpr uint32_t AA_TINT = 0x7FFFD4;
constexpr uint32_t GRAPHICS_TINT = 0xFF7FAF;
constexpr uint32_t BASE_TINT = 0x7EE08A;

// The section colours (ATN): `base_sections` (tone mapping, grading, effects, output, About) one green, the AO, GI,
// SSS and AA their own, `engine_sections` (Graphics 2 of 2) pink.
inline void SetTints(std::initializer_list<std::string> base_sections, const std::vector<std::string>& engine_sections) {
  renodx::utils::settings::section_tints = {
      {lighting_settings::AO_SECTION, lighting_settings::AO_TINT},
      {lighting_settings::GI_SECTION, lighting_settings::GI_TINT},
      {SSS_SECTION, SSS_TINT},
      {AA_SECTION, AA_TINT},
  };
  for (const std::string& section : base_sections) renodx::utils::settings::section_tints.emplace_back(section, BASE_TINT);
  for (const std::string& section : engine_sections) {
    renodx::utils::settings::section_tints.emplace_back(section, GRAPHICS_TINT);
  }
}

// Settings Mode's pages (ATN): HDR & Effects (0): tone mapping, grading, effects, output; Graphics 1 of 2: the ambient
// occlusion, Global Illumination, screen-space shadows and anti-aliasing; Graphics 2 of 2 (`engine_sections`): the engine
// graphics and their tests. About and the mode rows (Settings Mode, Ryse's Simple / Advanced) on every page. `mode`: the
// Settings Mode slider's value. A setting without its own visibility shows on its page.
inline void AssignPages(std::vector<renodx::utils::settings::Setting*>* settings, const float* mode,
                        const std::vector<std::string>& engine_sections, const std::vector<std::string>& graphics_sections = {}) {
  for (auto* setting : *settings) {
    if (setting->key == "SettingsMode" || setting->key == "SettingsAdvanced" || setting->section == "About") continue;
    int page = 0;
    if (std::ranges::find(engine_sections, setting->section) != engine_sections.end()) {
      page = 2;
    } else if (setting->section == lighting_settings::AO_SECTION || setting->section == lighting_settings::GI_SECTION
               || setting->section == SSS_SECTION || setting->section == AA_SECTION
               || std::ranges::find(graphics_sections, setting->section) != graphics_sections.end()) {
      page = 1;
    }
    setting->is_visible = [page, mode, shown = setting->is_visible] {
      return (static_cast<int>(*mode) == page) && (shown == nullptr || shown());
    };
  }
}

}  // namespace twattila::feature_settings

namespace twattila::graphics_page {

inline const std::string AA_SECTION = "Anti-Aliasing and Upscaling";
inline const std::string AO_SECTION = "Ambient Occlusion";
inline const std::string SHADOWS_SECTION = "Shadows";
inline const std::string GI_SECTION = "Global Illumination";
inline const std::string REFLECTIONS_SECTION = "Reflections and Water";
inline const std::string RT_SECTION = "Ray Tracing Extra Options";
// Light Through Foliage's and the smoke's shadows without rays' defaults where a game run has shown them (Attila's).
constexpr float FOLIAGE_LIGHT_DEFAULT = 0.5f;
constexpr float SMOKE_MAP_DEFAULT = 1.f;
constexpr uint32_t TITLE_TINT = 0x7FBFFF;
constexpr uint32_t MORE_TINT = 0xFFB86B;
constexpr uint32_t WARNING_TINT = 0xFF5050;
constexpr uint32_t NOTICE_TINT = 0xFFE066;
using credits::FULL_DOWNLOAD_NOTE;
using credits::NO_RAYS_NOTE;

// Rows saved at an old default (a preset saves every row, hidden ones too), cleared once: `keys` out of the three presets
// where `revision_key` (the game's SettingsRevision unless named) is below `revision`, which it becomes; a preset for
// which `keep` (given its ini section) is true keeps them. In order of revision, before settings::Use.
inline void ClearSavedRows(int revision, std::initializer_list<const char*> keys, const char* revision_key = "SettingsRevision",
                           const std::function<bool(const std::string&)>& keep = {}) {
  const std::string& global = renodx::utils::settings::global_name;
  if (int saved = 0; reshade::get_config_value(nullptr, global.c_str(), revision_key, saved) && saved >= revision) return;
  for (const char* suffix : {"-preset1", "-preset2", "-preset3"}) {
    const std::string preset = global + suffix;
    if (keep && keep(preset)) continue;
    for (const char* key : keys) {
      reshade::set_config_value(nullptr, preset.c_str(), key, static_cast<const char*>(nullptr));
    }
  }
  reshade::set_config_value(nullptr, global.c_str(), revision_key, revision);
}

// A row whose list changed: a saved place goes to its new one in `places` (by the old place; beyond them: the last), once in the three
// presets, under a revision of its own.
inline void MoveSavedPlaces(const char* key, const char* revision_key, std::initializer_list<float> places) {
  const std::string& global = renodx::utils::settings::global_name;
  if (int saved = 0; reshade::get_config_value(nullptr, global.c_str(), revision_key, saved) && saved >= 1) return;
  for (const char* suffix : {"-preset1", "-preset2", "-preset3"}) {
    const std::string preset = global + suffix;
    int place = 0;
    if (reshade::get_config_value(nullptr, preset.c_str(), key, place) && place >= 0) {
      reshade::set_config_value(nullptr, preset.c_str(), key, places.begin()[std::min<size_t>(place, places.size() - 1)]);
    }
  }
  reshade::set_config_value(nullptr, global.c_str(), revision_key, 1);
}

// Ray-Traced Shadow Softness saved at an old value, cleared once in every add-on with the row (rt_scene.hpp's, Shogun
// 2's, Ryse's) under a revision of its own (no other row's revision to wait for): the rows' default 0.5 and the RT/PT
// preset's 0.8 (also the row's default wherever graphics_page.hpp SetRaysPresetDefaults runs), both rays_preset.hpp
// SUN_SOFTNESS_DEFAULT since. Any other saved value is a choice and stays.
inline void ClearSavedSunSoftness() {
  ClearSavedRows(1, {"RayTracedShadowSoftness"}, "SunSoftnessRevision", [](const std::string& preset) {
    float saved = 0.f;
    return reshade::get_config_value(nullptr, preset.c_str(), "RayTracedShadowSoftness", saved) && saved != 0.5f && saved != 0.8f;
  });
  // 2: 0.75, the RT/PT preset's in Attila v2.0 to v2.5.7.
  ClearSavedRows(2, {"RayTracedShadowSoftness"}, "SunSoftnessRevision", [](const std::string& preset) {
    float saved = 0.f;
    return reshade::get_config_value(nullptr, preset.c_str(), "RayTracedShadowSoftness", saved) && saved != 0.75f;
  });
}

// Reflection Reuse at Own ReSTIR (2), which the RT/PT preset saved until R-2651, cleared once in every add-on with the row
// (rt_scene.hpp's, Shogun 2's, Ryse's) under a revision of its own; Off and From ReSTIR GI stay.
inline void ClearSavedOwnReflections() {
  ClearSavedRows(1, {"RayTracedReflectionReuse"}, "ReflectionReuseRevision", [](const std::string& preset) {
    float saved = 0.f;
    return reshade::get_config_value(nullptr, preset.c_str(), "RayTracedReflectionReuse", saved) && saved != 2.f;
  });
}

// A step that is gone from its list: nobody can choose it any more, so a saved one, an older build's after the update too, goes back to
// the default at every start: the list's ends would make another step of it. Before settings::Use, as ClearSavedRows.
inline void ClearGoneStep(const char* key, float gone) {
  for (const char* suffix : {"-preset1", "-preset2", "-preset3"}) {
    const std::string preset = renodx::utils::settings::global_name + suffix;
    if (float value = 0.f; reshade::get_config_value(nullptr, preset.c_str(), key, value) && value == gone) {
      reshade::set_config_value(nullptr, preset.c_str(), key, static_cast<const char*>(nullptr));
    }
  }
}

// Ray Reconstruction's list lost D and E (R-2360): a value saved for Off, NVIDIA's, D, E, F moved to its new place, once in
// every add-on with feature_settings.hpp's row, under a revision of its own: D and E to NVIDIA's Default, F to F.
inline void MoveSavedRayReconstruction() {
  MoveSavedPlaces("AntiAliasingRayReconstruction", "RayReconstructionRevision", {0.f, 1.f, 1.f, 1.f, 2.f});
}

inline renodx::utils::settings::Setting* Note(const std::string& label, const std::string& section, uint32_t tint, std::function<bool()> shown) {
  return new renodx::utils::settings::Setting{.value_type = renodx::utils::settings::SettingValueType::TEXT,
                                              .label = label,
                                              .section = section,
                                              .tint = tint,
                                              .is_visible = std::move(shown)};
}

inline renodx::utils::settings::Setting* EmptyLine(const std::string& section) {
  return new renodx::utils::settings::Setting{.value_type = renodx::utils::settings::SettingValueType::TEXT, .label = "", .section = section};
}

// A section's More Options: closed at each start, its colour the same on every section. It reads back into `open`, which
// its rows' visibility reads as they are drawn after it.
inline renodx::utils::settings::Setting* MoreOptions(const std::string& section, bool* open, std::function<bool()> shown) {
  return new renodx::utils::settings::Setting{
      .value_type = renodx::utils::settings::SettingValueType::CUSTOM,
      .label = "More Options##" + section,
      .section = section,
      .on_draw = [open] {
        ImGui::PushStyleColor(ImGuiCol_Text, renodx::utils::settings::ImVec4FromHex(MORE_TINT));
        *open = ImGui::TreeNodeEx("More Options", ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanFullWidth);
        ImGui::PopStyleColor();
        return false;
      },
      .is_visible = std::move(shown),
  };
}

}  // namespace twattila::graphics_page
