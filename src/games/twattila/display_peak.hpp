/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <optional>
#include <string>

#include <include/reshade.hpp>

#include "../../utils/settings.hpp"

// Whose Peak it is, kept over starts: "display" (the row follows the display's own peak) until the player moves it, then
// "player" until the row's Reset. A saved Peak alone does not tell: every save writes every row, a first start without
// Windows HDR too. The Divinity games'.
namespace twattila::display_peak {

constexpr const char* KEY = "peak_white_nits";
constexpr const char* OWNER_KEY = "PeakOwner";
static bool follows_display = false;

// Before settings::Use, which writes every row.
inline void LoadOwner() {
  std::string owner = renodx::utils::settings::ReadGlobalString(OWNER_KEY);
  if (owner.empty()) {
    // The first start with this key: a Peak an earlier version saved stays as the player's.
    const std::string preset = renodx::utils::settings::global_name + "-preset1";
    float saved_peak = 0.f;
    owner = (reshade::get_config_value(nullptr, preset.c_str(), KEY, saved_peak) ? "player" : "display");
    renodx::utils::settings::WriteGlobalString(OWNER_KEY, owner);
  }
  follows_display = (owner == "display");
}

// The Peak row's on_change_value: its Reset gives the row back to the display.
inline void OnChange(float, float value) {
  follows_display = (value == renodx::utils::settings::FindSetting(KEY)->default_value);
  renodx::utils::settings::WriteGlobalString(OWNER_KEY, (follows_display ? "display" : "player"));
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
