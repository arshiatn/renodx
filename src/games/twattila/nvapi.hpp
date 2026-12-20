/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

namespace twattila::nvapi {

// NVIDIA's NVAPI function `id` (nvapi_interface.h): null without NVIDIA's driver or when NvAPI_Initialize fails (the first
// call loads it, once).
// [OURS] loaded by hand: the official form is linking NVIDIA's nvapi64.lib / nvapi.lib, a new vendored dependency.
// [OURS] by its whole path: their library (R620: LoadModule, nvLoadSystemLibraryExW, LoadSystemLibraryInternal) asks by name
// alone on Windows 8 and later, LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32). By name Windows gives a DLL of
// that name that is loaded already, wherever it lies (test/tw_nvapi_path); this one comes from System32 only (R-2351 (6)).
inline void* Function(uint32_t id) {
  using Query = void*(__cdecl*)(uint32_t id);
  using Initialize = int(__cdecl*)();
  static const Query QUERY = [] {
    std::wstring path(MAX_PATH, L'\0');
    path.resize(GetSystemDirectoryW(path.data(), MAX_PATH));
    path += (sizeof(void*) == 8 ? L"\\nvapi64.dll" : L"\\nvapi.dll");
    HMODULE module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto query = (module != nullptr ? reinterpret_cast<Query>(GetProcAddress(module, "nvapi_QueryInterface")) : nullptr);
    const auto initialize = (query != nullptr ? reinterpret_cast<Initialize>(query(0x0150E828)) : nullptr);
    return (initialize != nullptr && initialize() == 0) ? query : nullptr;
  }();
  return (QUERY != nullptr ? QUERY(id) : nullptr);
}

}  // namespace twattila::nvapi
