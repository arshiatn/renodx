/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d12.h>

#include <array>
#include <filesystem>

// NVIDIA's Real-Time BVH Viewer beside ray tracing (tests only: rt_d3d12.hpp includes this in recorder builds; test/tw_bvh_viewer makes
// its dll). RENODX_TW_BVH_VIEWER=<tw_bvh_viewer.dll>: a window shows the scene's top levels live, with their units, clusters and leaf
// micromaps. Unset, nothing is loaded. It works in the lists of ray tracing itself: never in a timed run, never beside a compared picture.
namespace twattila::dlaa_helper {

inline void (*end_viewer_frame)() = nullptr;

// Right behind the device's making, ahead of the first build: what was built before is not in its window.
inline void StartViewer(ID3D12Device* device) {
  std::array<wchar_t, MAX_PATH> path = {};
  const DWORD letters = GetEnvironmentVariableW(L"RENODX_TW_BVH_VIEWER", path.data(), MAX_PATH);
  if (letters == 0 || letters >= MAX_PATH) {
    return;
  }
  const HMODULE library = LoadLibraryW(path.data());
  if (library == nullptr) {
    return;
  }
  const auto start = reinterpret_cast<bool (*)(ID3D12Device*, const wchar_t*)>(GetProcAddress(library, "StartViewer"));
  // One device a process: a later scene's (after a GPU reset) is refused there and leaves the first one's window as it is.
  if (start != nullptr && start(device, std::filesystem::path(path.data()).replace_filename(L"bvh_viewer.log").c_str())) {
    end_viewer_frame = reinterpret_cast<void (*)()>(GetProcAddress(library, "EndViewerFrame"));
  }
}

}  // namespace twattila::dlaa_helper
