/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <format>
#include <optional>
#include <string>

#include <include/reshade.hpp>

#include "../../utils/settings.hpp"

// Whose Peak it is, kept over starts for each preset (each saves its own Peak): "display" (the row follows the display's own
// peak) until the player moves it, then "player" until the row's Reset. A saved Peak alone does not tell: every save writes
// every row, a first start without Windows HDR too. The Divinity games'.
namespace twattila::display_peak {

constexpr const char* KEY = "peak_white_nits";
constexpr const char* OWNER_KEY = "PeakOwner";
static bool follows_display = false;

// The chosen preset's owner: the first preset's under the plain key, which Divinity 1 saved before the others had theirs.
inline std::string OwnerKey() {
  const int preset = renodx::utils::settings::preset_index;
  return (preset > 1 ? std::format("{}{}", OWNER_KEY, preset) : std::string(OWNER_KEY));
}

// The chosen preset's owner, at the add-on's start and at each choice of a preset.
inline void LoadOwner() {
  if (renodx::utils::settings::IsPresetOff()) {
    follows_display = false;
    return;
  }
  const std::string key = OwnerKey();
  std::string owner = renodx::utils::settings::ReadGlobalString(key);
  if (owner.empty()) {
    // The first time with this key: a Peak an earlier version saved stays as the player's.
    float saved_peak = 0.f;
    const std::string preset = renodx::utils::settings::GetCurrentPresetName();
    owner = (reshade::get_config_value(nullptr, preset.c_str(), KEY, saved_peak) ? "player" : "display");
    renodx::utils::settings::WriteGlobalString(key, owner);
  }
  follows_display = (owner == "display");
}

// settings::Use's function for a chosen preset (its rows are loaded): a Peak that follows is the display's at once.
inline void OnPresetChanged() {
  LoadOwner();
  if (follows_display) {
    renodx::utils::settings::UpdateSetting(KEY, renodx::utils::settings::FindSetting(KEY)->default_value);
  }
}

// The Peak row's on_change_value: its Reset gives the row back to the display.
inline void OnChange(float, float value) {
  follows_display = (value == renodx::utils::settings::FindSetting(KEY)->default_value);
  renodx::utils::settings::WriteGlobalString(OwnerKey(), (follows_display ? "display" : "player"));
}

// Each swap chain, with its display's peak (none: Windows HDR off): the row's Reset value, and the row itself while it follows
// the display.
inline void Follow(const std::optional<float>& peak) {
  auto* setting = renodx::utils::settings::FindSetting(KEY);
  setting->can_reset = true;
  if (!peak.has_value() || *peak < setting->min) return;
  setting->default_value = *peak;
  setting->max = std::max(*peak, setting->max);
  if (follows_display) {
    renodx::utils::settings::UpdateSetting(KEY, *peak);
  }
}

}  // namespace twattila::display_peak
