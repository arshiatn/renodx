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

#include "../../utils/log.hpp"
#include "../../utils/settings.hpp"
#include "./module_version.hpp"
#include "./settings_pages.hpp"

// Releases carried their version in the file name (renodx-twrome2-v1.04.addon32) or came as two add-ons
// (renodx-rysesonofrome_dlss-v1.01.addon64): a new file replaces neither, ReShade loads them all, and each hooks the game
// and changes its picture once more.
namespace twattila::old_addon_files {

// True where an older file of this add-on (`stem`: "renodx-<game>") lies next to it: the page then only names the files to
// delete, and the caller attaches nothing, since an older version cannot be told to stay off. Older: a lower file version
// (CMakeLists.txt: the build's UTC time), of two equal ones the first by name, so that of any number of files one works.
inline bool StandAside(HMODULE addon_module, std::wstring_view stem, renodx::utils::settings::Settings* settings) {
  std::wstring module_path(MAX_PATH, L'\0');
  module_path.resize(GetModuleFileNameW(addon_module, module_path.data(), MAX_PATH));
  const std::filesystem::path own_file(module_path);
  const std::wstring own_name = own_file.filename().wstring();
  const auto own_version = ModuleFileVersion(addon_module);
  constexpr const wchar_t* OWN_EXTENSION = (sizeof(void*) == 8 ? L".addon64" : L".addon32");  // ReShade loads this and .addon
  std::string old_files;
  std::error_code error;
  for (std::filesystem::directory_iterator file(own_file.parent_path(), error), end; !error && file != end; file.increment(error)) {
    const std::filesystem::path other_file = file->path().filename();
    const std::wstring name = other_file.wstring();
    // Another game's name goes on after the stem (twwarhammer, twwarhammer2).
    if (_wcsnicmp(name.c_str(), stem.data(), stem.size()) != 0 || std::iswalnum(name[stem.size()]) != 0) continue;
    const std::wstring extension = other_file.extension().wstring();
    if (_wcsicmp(extension.c_str(), L".addon") != 0 && _wcsicmp(extension.c_str(), OWN_EXTENSION) != 0) continue;
    const int name_order = _wcsicmp(name.c_str(), own_name.c_str());
    if (name_order == 0) continue;
    // As data: none of its code runs. A file that does not open has no version and counts as older.
    const HMODULE image = LoadLibraryExW(file->path().c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    const auto version = (image != nullptr ? ModuleFileVersion(image) : std::nullopt);
    if (image != nullptr) {
      FreeLibrary(image);
    }
    if (version > own_version || (version == own_version && name_order > 0)) continue;
    const std::u8string text = other_file.u8string();
    old_files.append(old_files.empty() ? "" : ", ").append(text.begin(), text.end());
  }
  if (old_files.empty()) return false;

  const std::string note = "This add-on is off: an older version of it is in the game folder too. Delete " + old_files + " and restart the game.";
  renodx::utils::log::w("[RenoDX] ", note);
  *settings = {graphics_page::Note(note, "General", graphics_page::WARNING_TINT, [] { return true; })};
  renodx::utils::settings::use_presets = false;
  renodx::utils::settings::Use(DLL_PROCESS_ATTACH, settings);
  return true;
}

}  // namespace twattila::old_addon_files
