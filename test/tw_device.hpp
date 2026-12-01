/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The tests' adapter: the high-performance GPU, WARP only when a test needs it (warp = true, its reason at the call) or
 * when RENODX_TW_TEST_WARP=1 (run.ps1 -Warp). Never a silent WARP fallback: no GPU = no adapter = the test fails.
 */

#pragma once

#include <cstdio>

#include <windows.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#pragma comment(lib, "dxgi.lib")

namespace tw_test {

// Null when there is none (a line on stderr): D3D11CreateDevice with it and D3D_DRIVER_TYPE_UNKNOWN then fails;
// D3D12 callers check it, since D3D12CreateDevice(nullptr) would take the default adapter.
inline Microsoft::WRL::ComPtr<IDXGIAdapter1> Adapter(bool warp = false) {
  if (char value[2] = {}; GetEnvironmentVariableA("RENODX_TW_TEST_WARP", value, sizeof(value)) == 1 && value[0] == '1') {
    warp = true;
  }
  Microsoft::WRL::ComPtr<IDXGIFactory6> factory;
  if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())))) {
    std::fprintf(stderr, "tw_test::Adapter: no DXGI 1.6 factory\n");
    return nullptr;
  }
  Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
  if (warp) {
    if (FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(adapter.GetAddressOf())))) {
      std::fprintf(stderr, "tw_test::Adapter: no WARP adapter\n");
      return nullptr;
    }
  } else if (FAILED(factory->EnumAdapterByGpuPreference(
                 0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(adapter.GetAddressOf())))) {
    std::fprintf(stderr, "tw_test::Adapter: no GPU adapter\n");
    return nullptr;
  }
  DXGI_ADAPTER_DESC1 desc = {};
  adapter->GetDesc1(&desc);
  // With no hardware GPU the first high-performance adapter is the Basic Render Driver (WARP): not a GPU run.
  if (!warp && (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) {
    std::fprintf(stderr, "tw_test::Adapter: no GPU adapter (only %ls)\n", desc.Description);
    return nullptr;
  }
  std::printf("tw_test::Adapter: %ls\n", desc.Description);
  return adapter;
}

}  // namespace tw_test
