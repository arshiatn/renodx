/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <format>
#include <string>

#include "../dlaa_bridge.h"

namespace twattila::dlaa_helper {

// The addon's block of `version` (SharedBytes(version) long), readable as a whole Shared; null: `why`, the block is refused.
// An older addon's block ends before this helper's Shared does, and clang may load a field ahead of the version check
// that guards it (a reference is dereferenceable over its whole type: tw_helper_lifetime's v20 block faulted at
// rt_di_flags, R-2322 Y1, R-2389). Its view then sits in a placeholder of a whole Shared whose pages after it are committed
// read-only zeros (VirtualAlloc2, MapViewOfFile3: Windows 10 1803), so such a load reads 0 and the version decides.
// [OURS: where they cannot be made (Windows before 10 1803, or a failure there) the block is refused, what was made given
// back: a view alone faults on that load. That older addon then runs without this helper: no DLSS, no ray tracing.]
// CONTROL_BLOCK_VIEW_ALONE (tw_bridge_old_block): the view alone.
inline dlaa_bridge::Shared* MapSharedBlock(HANDLE mapping, uint32_t version, std::string* why) {
  SYSTEM_INFO system = {};
  GetSystemInfo(&system);
  const size_t view_bytes = (dlaa_bridge::SharedBytes(version) + system.dwPageSize - 1) / system.dwPageSize * system.dwPageSize;
#if defined(CONTROL_BLOCK_VIEW_ALONE)
  constexpr bool ends_short = false;
#else
  const bool ends_short = view_bytes < sizeof(dlaa_bridge::Shared);  // v31's last page holds a whole Shared
#endif
  if (!ends_short) {
    auto* const shared = static_cast<dlaa_bridge::Shared*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, dlaa_bridge::SharedBytes(version)));
    if (shared == nullptr) *why = std::format("the view not mapped (error {})", GetLastError());
    return shared;
  }
  const HMODULE kernelbase = GetModuleHandleW(L"kernelbase.dll");
  const auto virtual_alloc2 = reinterpret_cast<decltype(&VirtualAlloc2)>(GetProcAddress(kernelbase, "VirtualAlloc2"));
  const auto map_view3 = reinterpret_cast<decltype(&MapViewOfFile3)>(GetProcAddress(kernelbase, "MapViewOfFile3"));
  if (virtual_alloc2 == nullptr || map_view3 == nullptr) {
    *why = "no zeros after its view: VirtualAlloc2 or MapViewOfFile3 missing (before Windows 10 1803)";
    return nullptr;
  }
  const size_t whole_bytes = (sizeof(dlaa_bridge::Shared) + system.dwAllocationGranularity - 1) / system.dwAllocationGranularity * system.dwAllocationGranularity;
  auto* const base = static_cast<uint8_t*>(virtual_alloc2(nullptr, nullptr, whole_bytes, MEM_RESERVE | MEM_RESERVE_PLACEHOLDER, PAGE_NOACCESS, nullptr, 0));
  if (base == nullptr) {
    *why = std::format("no zeros after its view: the placeholder not reserved (error {})", GetLastError());
    return nullptr;
  }
  // The placeholder split into the view's part and the rest, the view mapped into the first, the zeros into the second.
  if (VirtualFree(base, view_bytes, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER) == FALSE) {
    *why = std::format("no zeros after its view: the placeholder not split (error {})", GetLastError());
    VirtualFree(base, 0, MEM_RELEASE);
    return nullptr;
  }
  if (map_view3(mapping, nullptr, base, 0, view_bytes, MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE, nullptr, 0) == nullptr) {
    *why = std::format("the view not mapped into its placeholder (error {})", GetLastError());
    VirtualFree(base, 0, MEM_RELEASE);
  } else if (virtual_alloc2(nullptr, base + view_bytes, whole_bytes - view_bytes, MEM_RESERVE | MEM_COMMIT | MEM_REPLACE_PLACEHOLDER, PAGE_READONLY, nullptr, 0)
             == nullptr) {
    *why = std::format("the zeros not committed after its view (error {})", GetLastError());
    UnmapViewOfFile(base);
  } else {
    return reinterpret_cast<dlaa_bridge::Shared*>(base);
  }
  VirtualFree(base + view_bytes, 0, MEM_RELEASE);
  return nullptr;
}

}  // namespace twattila::dlaa_helper
