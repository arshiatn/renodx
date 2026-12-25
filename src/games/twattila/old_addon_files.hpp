/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <cwchar>
#include <cwctype>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

#include <deps/imgui/imgui.h>

#include <include/reshade.hpp>

#include "../../utils/log.hpp"
#include "../../utils/settings.hpp"
#include "./settings_pages.hpp"

// Files of an earlier version next to this one. ReShade starts one add-on for each exported NAME and refuses the next
// (addon_manager.cpp, ReShadeRegisterAddon). Every version of this add-on exports "RenoDX", so the first of them in the folder's
// order runs, the old one too (renodx-twrome2-v1.04.addon32 comes before renodx-twrome2.addon32). The former DLSS add-ons
// (renodx-rysesonofrome_dlss-v1.01.addon64) export a name of their own: they run beside this one, and each hooks the game and
// changes its picture once more.
namespace twattila::old_addon_files {

// The other add-on files in the add-on's folder that begin with `start`, for a line of text ("": none).
inline std::string FilesBeside(HMODULE addon_module, const std::wstring& start) {
  std::wstring module_path(MAX_PATH, L'\0');
  module_path.resize(GetModuleFileNameW(addon_module, module_path.data(), MAX_PATH));
  const std::filesystem::path own_file(module_path);
  constexpr const wchar_t* OWN_EXTENSION = (sizeof(void*) == 8 ? L".addon64" : L".addon32");  // ReShade loads this and .addon
  std::string files;
  std::error_code error;
  for (std::filesystem::directory_iterator file(own_file.parent_path(), error), end; !error && file != end; file.increment(error)) {
    const std::filesystem::path other_file = file->path().filename();
    const std::wstring name = other_file.wstring();
    // Another game's name goes on after the start (twwarhammer, twwarhammer2).
    if (_wcsnicmp(name.c_str(), start.c_str(), start.size()) != 0 || std::iswalnum(name[start.size()]) != 0) continue;
    const std::wstring extension = other_file.extension().wstring();
    if (_wcsicmp(extension.c_str(), L".addon") != 0 && _wcsicmp(extension.c_str(), OWN_EXTENSION) != 0) continue;
    if (_wcsicmp(name.c_str(), own_file.filename().c_str()) == 0) continue;
    const std::u8string text = other_file.u8string();
    files.append(files.empty() ? "" : ", ").append(text.begin(), text.end());
  }
  return files;
}

// Registers the add-on (`stem`: "renodx-<game>"). Where ReShade refuses it, an older file has most likely taken the name: no page
// can show that, so ReShade's log names the files. For AddonInit, not DllMain (it reads the folder).
[[nodiscard]] inline bool Register(HMODULE addon_module, std::wstring_view stem) {
  if (reshade::register_addon(addon_module)) return true;
  // ReShade 6.6.0 to 6.6.2 lists the add-on first and then has no table for its ImGui version (reshade.hpp, register_addon): taken
  // back here, or "RenoDX" stays in ReShade's list after the unload. Nothing happens where ReShade refused the add-on itself.
  reshade::unregister_addon(addon_module);
  if (const std::string others = FilesBeside(addon_module, std::wstring(stem)); !others.empty()) {
    renodx::utils::log::w("[RenoDX] This add-on was not started: ReShade starts only one RenoDX add-on, and the game folder also holds ",
                          others, ". Delete the old file and restart the game.");
  }
  return false;
}

// True where the former DLSS add-on of this one lies next to it: the page then only names the files to delete, and the caller
// attaches nothing, since that add-on cannot be told to stay off. Never for another file: ReShade does not start it, and nothing
// would run.
inline bool StandAside(HMODULE addon_module, std::wstring_view stem, renodx::utils::settings::Settings* settings) {
  const std::string old_files = FilesBeside(addon_module, std::wstring(stem) + L"_dlss");
  if (old_files.empty()) return false;

  const std::string note = "This add-on is off: an older version of it is in the game folder too. Delete " + old_files + " and restart the game.";
  renodx::utils::log::w("[RenoDX] ", note);
  *settings = {graphics_page::Note(note, "General", graphics_page::WARNING_TINT, [] { return true; })};
  renodx::utils::settings::use_presets = false;
  renodx::utils::settings::Use(DLL_PROCESS_ATTACH, settings);
  return true;
}

}  // namespace twattila::old_addon_files
