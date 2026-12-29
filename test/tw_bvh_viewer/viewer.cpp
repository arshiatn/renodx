/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The bridge between the helper's recorder build (dlaa_helper/rt_viewer.hpp) and NVIDIA's Real-Time BVH Viewer: her Sampler's
// black-box layer (hooks on the acceleration structure builds, copies and submits, compute state put back) started on the helper's
// own device. Her injection into other programs (BvhvSampler.exe, its window hook) is left out: the helper loads this file itself.

#include <windows.h>

#include <d3d12.h>

#include <atomic>
#include <cstdio>
#include <string>

#include "Connection.h"
#include "Dx12Layer.h"

SamplerConnection g_Connection = {};

// Her window's thread, which nobody lets go when the program ends: its std::thread would call std::terminate there (0xC0000409).
struct PresentThread : NvBvhViewerD3D12 {
  static void Join(NvBvhViewerD3D12* viewer) { (viewer->*&PresentThread::DestroyAsyncPresentThread)(); }
};

// Its window and its own log, bvh_viewer.log beside this file, for the first device it is given.
extern "C" __declspec(dllexport) bool StartViewer(ID3D12Device* device, const wchar_t* log_path) {
  if (g_Connection.IsOpened()) {
    return false;
  }
  FILE* log = nullptr;
  if (_wfreopen_s(&log, log_path, L"w", stdout) == 0) {
    setvbuf(stdout, nullptr, _IONBF, 0);
  }
  SamplerConnection::HostDesc host = {
      .hostPath = L"",
      .targetName = nullptr,
      .processFilterPath = nullptr,
      // Inline: needed for partitioned top levels and clusters [NV: BvhvSampler.cpp, --inlineRendering].
      .viewerSettings = {.width = 1920, .height = 1080, .inlineRendering = true},
      .hostPID = GetCurrentProcessId(),
  };
  if (!g_Connection.Open(&host)) {
    return false;
  }
  g_Layer.InitializeDx12Device(device);
  g_Connection.GetLog()->PrintPosted();
  return g_Layer.m_BvhViewer.IsActive();
}

// A frame's end: the helper never presents, her layer's own mark.
extern "C" __declspec(dllexport) void EndViewerFrame() {
  g_Layer.m_BvhViewer.OnNewFrame();
  g_Connection.GetLog()->PrintPosted();
}

BOOL APIENTRY DllMain(HMODULE, DWORD reason, LPVOID process_ends) {
  if (reason == DLL_PROCESS_DETACH && process_ends != nullptr) {
    g_Layer.m_Terminating = true;  // its thread is gone already [NV: BvhvSamplerD3D12.cpp DllMain]
    PresentThread::Join(&g_Layer.m_BvhViewer);
  }
  return TRUE;
}
