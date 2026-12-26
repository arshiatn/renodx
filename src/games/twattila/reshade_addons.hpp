/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// ReShade's two built-in add-ons, turned off once for every player: RenoDX's passes read nothing they make, and Generic
// Depth counts every draw even with no effect loaded. ReShade.ini's [ADDON] DisabledAddons is the list ReShade's own Add-ons
// page writes: the bare name for a built-in add-on, "name@file" for the others (runtime_gui.cpp, draw_gui_addons).
#pragma once

#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/log.hpp"
#include "../../utils/path.hpp"
#include "../../utils/settings.hpp"

namespace twattila::reshade_addons {

inline constexpr std::string_view GENERIC_DEPTH = "Generic Depth";
inline constexpr std::string_view EFFECT_RUNTIME_SYNC = "Effect Runtime Sync";

// Adds `names` to the disabled add-ons, each once per ReShade.ini, whatever the player has there. A mark a name in RenoDX's own
// section keeps it at once: an add-on the player turns back on stays on, and a ReShade.ini copied from a game that leaves a name
// out still gets it. ReShade has read the list before it loads this add-on (addon_manager.cpp, load_addons), so it works from the
// next start at the latest: a game that frees its first device has ReShade load the add-ons a second time.
inline void TurnOffOnce(std::initializer_list<std::string_view> names = {GENERIC_DEPTH, EFFECT_RUNTIME_SYNC}) {
  const auto mark = [](std::string_view name) { return "TurnedOffOnce " + std::string(name); };
  const std::string& section = renodx::utils::settings::global_name;
  std::vector<std::string_view> pending;
  for (const std::string_view name : names) {
    int done = 0;
    if (!reshade::get_config_value(nullptr, section.c_str(), mark(name).c_str(), done) || done == 0) {
      pending.push_back(name);
    }
  }
  if (pending.empty()) return;

  // ReShade would try to save at the first frame, fail, and do so again at every start.
  const std::filesystem::path ini = renodx::utils::path::GetReShadeBasePath() / L"ReShade.ini";
  const HANDLE writable = CreateFileW(ini.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (writable != INVALID_HANDLE_VALUE) {
    CloseHandle(writable);
  } else if (GetLastError() != ERROR_FILE_NOT_FOUND) {
    renodx::utils::log::w("ReShade.ini can't be written: ReShade's built-in add-ons stay as they are.");
    return;
  }

  // ReShade hands a list over as its entries, each with a null character behind it, and takes it back the same way.
  size_t listed_size = 0;
  std::string listed;
  if (reshade::get_config_value(nullptr, "ADDON", "DisabledAddons", nullptr, &listed_size)) {
    listed.resize(listed_size);
    reshade::get_config_value(nullptr, "ADDON", "DisabledAddons", listed.data(), &listed_size);
    listed.resize(listed_size);
  }
  std::vector<std::string_view> entries;
  for (size_t offset = 0; offset < listed.size(); offset += entries.back().size() + 1) {
    entries.emplace_back(listed.data() + offset);
  }

  std::string added;
  std::string added_names;
  for (const std::string_view name : pending) {
    reshade::set_config_value(nullptr, section.c_str(), mark(name).c_str(), 1);
    if (std::ranges::find(entries, name) != entries.end()) continue;
    added.append(name).push_back('\0');
    added_names.append(added_names.empty() ? "" : ", ").append(name);
  }
  if (!added.empty()) {
    listed += added;
    reshade::set_config_value(nullptr, "ADDON", "DisabledAddons", listed.data(), listed.size());
    renodx::utils::log::i("Turned off from the next game start, this once: ReShade's own ", added_names,
                          ". RenoDX does not use them; ReShade's Add-ons page turns them back on for good.");
  }
}

}  // namespace twattila::reshade_addons
