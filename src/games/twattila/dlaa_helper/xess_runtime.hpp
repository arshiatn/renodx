/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

namespace twattila::dlaa_helper {

// Intel's XeSS DLLs ask for this Visual C++ runtime [Intel: XeSS 3.0.2 xess_sr_developer_guide_english.md:227,
// xess_fg_developer_guide_english.md:84, :104].
inline constexpr const char* XESS_RUNTIME = "Visual C++ 2015-2022 x64 runtime, 14.40.33810 or later";

// For the status line, once one of Intel's DLLs is loaded: the runtime it got is an older one (empty: it is not). Said, not refused: the
// functions those DLLs take stand in older ones too.
inline std::string OldXessRuntime() {
  const HMODULE runtime = GetModuleHandleW(L"msvcp140.dll");
  if (runtime == nullptr) return {};
  std::array<wchar_t, MAX_PATH> path = {};
  GetModuleFileNameW(runtime, path.data(), static_cast<DWORD>(path.size()));
  std::vector<uint8_t> version(GetFileVersionInfoSizeW(path.data(), nullptr));
  VS_FIXEDFILEINFO* info = nullptr;
  UINT bytes = 0;
  if (version.empty() || GetFileVersionInfoW(path.data(), 0, static_cast<DWORD>(version.size()), version.data()) == FALSE
      || VerQueryValueW(version.data(), L"\\", reinterpret_cast<void**>(&info), &bytes) == FALSE || bytes < sizeof(*info)) {
    return {};
  }
  const std::array<uint32_t, 3> here = {HIWORD(info->dwFileVersionMS), LOWORD(info->dwFileVersionMS), HIWORD(info->dwFileVersionLS)};
  if (here >= std::array<uint32_t, 3>{14, 40, 33810}) return {};
  return std::format("; Intel asks for the {} (here {}.{}.{})", XESS_RUNTIME, here[0], here[1], here[2]);
}

}  // namespace twattila::dlaa_helper
