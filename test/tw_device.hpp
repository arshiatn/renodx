/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The tests' adapter: the high-performance GPU, WARP only when a test needs it (warp = true, its reason at the call) or
 * when RENODX_TW_TEST_WARP=1 (run.ps1 -Warp; Warp()). Never a silent WARP fallback: no GPU = no adapter = the test fails.
 * PrivateGb / MaxPrivateGb: the 4K tests' commit line and stop.
 * MatchVariant: a draw judged against the compiled variant of its reference it matches (R-650).
 * Unbuffered stdout for every includer (R-670).
 */

#pragma once

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include <windows.h>
#include <psapi.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#pragma comment(lib, "dxgi.lib")

namespace tw_test {

// Every test that includes this header runs with unbuffered stdout (R-670): piped (run.ps1's Tee-Object, an agent's
// capture) stdout is fully buffered, and a crash drops every line after the last flush. Set by this variable's
// initializer, so no main has to: the language may defer it (never odr-used), but clang-cl runs it at CRT start and
// keeps it under /OPT:REF (checked with the tests' flags on link.exe and lld-link, ktt1_ 12-02).
inline const int UNBUFFERED_STDOUT = std::setvbuf(stdout, nullptr, _IONBF, 0);

// RENODX_TW_TEST_WARP=1 (run.ps1 -Warp): the run is on WARP. The one read of it (R-776): Adapter's choice and the
// tests' byte gates follow the same value. The graphics card is the default and where the tests run (ATN 12-22, replaces
// the 12-04 rule "WARP = the gate"); WARP draws only when it is asked for by name.
inline bool Warp() {
  char value[2] = {};
  return GetEnvironmentVariableA("RENODX_TW_TEST_WARP", value, sizeof(value)) == 1 && value[0] == '1';
}

// The process's private bytes (its commit) in GB, now or its peak.
inline double PrivateGb(bool peak) {
  PROCESS_MEMORY_COUNTERS_EX counters = {.cb = sizeof(counters)};
  GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters));
  return double(peak ? counters.PeakPagefileUsage : counters.PrivateUsage) / double(1ull << 30);
}

// RENODX_TW_TEST_MAX_PRIVATE_GB (default 16): past it a 4K test stops (a setup failure). Two 4K tests beside each other
// once took the PC's whole commit (12-04).
inline double MaxPrivateGb() {
  char text[16] = {};
  return GetEnvironmentVariableA("RENODX_TW_TEST_MAX_PRIVATE_GB", text, sizeof(text)) != 0 ? std::atof(text) : 16.0;
}

// Null when there is none (a line on stderr): D3D11CreateDevice with it and D3D_DRIVER_TYPE_UNKNOWN then fails;
// D3D12 callers check it, since D3D12CreateDevice(nullptr) would take the default adapter.
// On WARP, RENODX_TW_WARP_DLL=<full path> loads that d3d10warp.dll first (R-578 F3, test only: the NuGet
// Microsoft.Direct3D.WARP; its README: LoadLibrary by full path before the first device). Unset = the system WARP.
inline Microsoft::WRL::ComPtr<IDXGIAdapter1> Adapter(bool warp = false) {
  warp = warp || Warp();
  if (const wchar_t* warp_dll = _wgetenv(L"RENODX_TW_WARP_DLL"); warp && warp_dll != nullptr && *warp_dll != L'\0') {
    if (LoadLibraryW(warp_dll) == nullptr) {
      std::fprintf(stderr, "tw_test::Adapter: RENODX_TW_WARP_DLL=%ls did not load (error %lu)\n", warp_dll, GetLastError());
      return nullptr;
    }
    std::printf("tw_test::Adapter: WARP loaded from %ls (RENODX_TW_WARP_DLL)\n", warp_dll);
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

// NVIDIA's driver (RTX 5090, 12-01) may run a refactoringAllowed pixel shader, the game's and ours alike, as one of two
// compiled variants at whole draws (R-641): the same inputs come out two ways, and in the same variant ours is the
// game's to the bit (R-650's A/A). So `pass` is judged against the variant of its reference it matches (off(pass,
// variant) == 0). While none does, the reference and the pass are drawn again (8 tries), and only a proven flip (a
// reference unequal bit for bit to every variant seen, or the pass unequal to its earlier draw) or one variant seen so
// far may try again. Each new variant's and each flip's gap (gap(a, b): values apart) goes into largest_gap.
// With `draws` (the pass's first draw in it), every distinct draw of the pass is kept there and must match a variant as
// well: a pass that flipped into a variant whose reference never showed is not let off by a redraw that matches.
// Returns the index of the variant `pass` matches, 0 when none does.
template <typename Pass, typename Off, typename Gap, typename BitEqual, typename DrawReference, typename DrawPass>
size_t MatchVariant(const Off& off, const Gap& gap, const BitEqual& bit_equal, const DrawReference& draw_reference,
                    const DrawPass& draw_pass, const std::string& label, std::vector<Pass>* variants, Pass* pass,
                    size_t* largest_gap, std::vector<Pass>* draws = nullptr) {
  const auto variant_of = [&](const Pass& draw) {
    const auto found = std::ranges::find_if(*variants, [&](const Pass& variant) { return off(draw, variant) == 0; });
    return static_cast<size_t>(found - variants->begin());
  };
  for (int tries = 1;; ++tries) {
    const size_t index = variant_of(*pass);
    const size_t matched = (index < variants->size()) ? index : 0;
    const bool every_draw =
        (draws == nullptr)
        || std::ranges::all_of(*draws, [&](const Pass& draw) { return variant_of(draw) < variants->size(); });
    if (index < variants->size() && every_draw) return index;
    if (tries == 8) return matched;
    Pass reference = draw_reference();
    Pass again = draw_pass();
    const bool new_variant =
        std::ranges::none_of(*variants, [&](const Pass& variant) { return bit_equal(variant, reference); });
    const bool pass_flipped = !bit_equal(again, *pass);
    const size_t reference_gap = new_variant ? gap(reference, (*variants)[0]) : 0;
    const size_t pass_gap = pass_flipped ? gap(again, *pass) : 0;
    *largest_gap = (std::max)({*largest_gap, reference_gap, pass_gap});
    std::printf(
        "  %s: try %d, a new reference variant %d (%zu values off the first), the pass flipped %d (%zu values)\n",
        label.c_str(), tries + 1, new_variant ? 1 : 0, reference_gap, pass_flipped ? 1 : 0, pass_gap);
    if (!new_variant && !pass_flipped && variants->size() > 1) return matched;
    if (new_variant) variants->push_back(std::move(reference));
    if (draws != nullptr && std::ranges::none_of(*draws, [&](const Pass& draw) { return bit_equal(draw, again); })) {
      draws->push_back(again);
    }
    *pass = std::move(again);
  }
}

}  // namespace tw_test
