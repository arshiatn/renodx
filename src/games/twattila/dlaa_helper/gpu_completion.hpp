/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cwchar>
#ifdef RENODX_TW_TEST_GPU_WAITS
#include <atomic>
#include <cstdlib>
#endif

namespace twattila::dlaa_helper {

// The Agility SDK beside the helper (D3D12\D3D12Core.dll), for a device factory of its own: ray tracing's device, FSR's where Windows'
// own D3D12 is too old for FSR 4.
inline constexpr UINT AGILITY_SDK_VERSION = 621;
inline constexpr GUID SDK_CONFIGURATION = {0x7cda6aca, 0xa03e, 0x49c8, {0x94, 0x58, 0x03, 0x34, 0xd2, 0x0e, 0x07, 0xce}};  // CLSID_D3D12SDKConfiguration

// The Agility SDK's folder for CreateDeviceFactory, from the helper's exe: Microsoft's own value [DirectX-Specs D3D12Redistributable.md,
// D3D12SDKPath: UTF-8, relative to the exe]. Not the folder's full path in the PC's code page: Windows does not find "D:\M\u00FCller\..." by it.
inline constexpr const char* AGILITY_SDK_PATH = ".\\D3D12\\";

// The test harnesses' faults: `variable`=<n> (0: none), the n-th call its owner counts. A device removed there, as a GPU hang
// removes it (main.cpp makes a new one): RENODX_TW_TEST_DEVICE_REMOVAL, Ray Reconstruction's evaluations;
// RENODX_TW_TEST_FG_DEVICE_REMOVAL, frame generation's presents (Streamline's or FSR's / XeSS's);
// RENODX_TW_TEST_RAYS_DEVICE_REMOVAL, ray tracing's devices, right after each is made. A creation refused as for want of
// video memory: RENODX_TW_TEST_DLSS_CREATE_FAILS, RENODX_TW_TEST_RR_CREATE_FAILS (RENODX_TW_TEST_DLSS_CREATE_FAILS_WIDTH=<w>,
// RENODX_TW_TEST_RR_CREATE_FAILS_WIDTH=<w>: each one at that input width; the latter -1: at any). An evaluation of DLSS that fails:
// RENODX_TW_TEST_DLSS_EVALUATION_FAILS. No size of NVIDIA's below 100 % at an output width: RENODX_TW_TEST_DLSS_NO_SIZE_WIDTH=<w>.
// No fault, but numbers that can be compared: RENODX_TW_TEST_FSR_FIXED_TIME=1, FSR's frame time the same at each frame.
inline long TestCallAt(const wchar_t* variable) {
  std::array<wchar_t, 16> value = {};
  if (GetEnvironmentVariableW(variable, value.data(), static_cast<DWORD>(value.size())) == 0) return 0;
  return std::wcstol(value.data(), nullptr, 10);
}

#ifdef RENODX_TW_TEST_GPU_WAITS
// A test build of the helper only (build.ps1 run with CL=-DRENODX_TW_TEST_GPU_WAITS, never shipped): `variable`=<n> in
// the environment makes every n-th wait of its kind in this process count as not done in time on a live device, which
// no harness can bring about on demand. RENODX_TW_TEST_GPU_TIMEOUT: WaitForGpu for work that still runs (a request's wait;
// one before a release then sees the fence done and goes on). RENODX_TW_TEST_GPU_RELEASE_STALL: WaitForGpuBeforeRelease,
// to its end.
inline bool TestWaitFails(const wchar_t* variable, std::atomic<uint32_t>* waits) {
  std::array<wchar_t, 16> value = {};
  if (GetEnvironmentVariableW(variable, value.data(), static_cast<DWORD>(value.size())) == 0) return false;
  const uint32_t every = std::wcstoul(value.data(), nullptr, 10);
  return every != 0 && ++*waits % every == 0;
}
#endif

// How long an owner waits for its own GPU work (a request's or a release's) before it counts as not done: Ray
// Reconstruction's, FSR's / XeSS's and DLSS's (ngx_backend.hpp). Frame generation keeps its own 10 s.
inline constexpr DWORD GPU_WAIT_TIMEOUT = 5000;

// RENODX_TW_FENCE_WAIT_MS (a test switch, R-708 F1; main.cpp sets it in the helper exe): the least time any wait below
// gives its fence, in ms: WARP at 3840x2160 needs far longer than a GPU. 0 (unset, every player): each owner's own.
inline DWORD test_fence_wait_ms = 0;

// True: nothing submitted up to `value` can still run. The fence passed it, or its device was removed (the fence then
// reads all ones: a GPU reset, and the owner makes a new device), or there is no fence (nothing was ever submitted).
// False: not proven within `timeout` on a live device; the caller must not reset or free what that work uses.
// Fence is a native D3D12 fence in production, or DLSS's ID3D11Fence (ngx_backend.hpp); the narrow template also permits
// deterministic registration-failure and removed-device controls in the test.
template <typename Fence>
bool WaitForGpu(Fence* fence, HANDLE event, uint64_t value, DWORD timeout) {
  if (fence == nullptr || fence->GetCompletedValue() >= value) return true;
#ifdef RENODX_TW_TEST_GPU_WAITS
  if (static std::atomic<uint32_t> waits = 0; TestWaitFails(L"RENODX_TW_TEST_GPU_TIMEOUT", &waits)) return false;
#endif
  if (event == nullptr) return false;
  timeout = std::max(timeout, test_fence_wait_ms);
  const ULONGLONG started = GetTickCount64();
  // A removal between the read above and here fails the registration.
  if (FAILED(fence->SetEventOnCompletion(value, event))) return fence->GetCompletedValue() >= value;
  for (;;) {
    if (fence->GetCompletedValue() >= value) return true;
    const ULONGLONG elapsed = GetTickCount64() - started;
    if (elapsed >= timeout) return false;
    if (WaitForSingleObject(event, static_cast<DWORD>(timeout - elapsed)) != WAIT_OBJECT_0) return false;
    // An older registration can wake this event. Only the fence proves completion.
  }
}

// Called when work that is about to lose its resources was not proven done on a live device. The helper exe sets it
// (main.cpp: one log line, then the process ends without unwinding its GPU owners). It stays null in any other process,
// which nothing here may end: the owner then goes on.
inline void (*unproven_gpu_completion)(const char* owner, uint64_t completed, uint64_t wanted) = nullptr;

// The wait before an owner frees what its submitted work uses (Close, a feature's release, a destructor).
template <typename Fence>
void WaitForGpuBeforeRelease(Fence* fence, HANDLE event, uint64_t value, DWORD timeout, const char* owner) {
#ifdef RENODX_TW_TEST_GPU_WAITS
  if (static std::atomic<uint32_t> releases = 0; fence != nullptr && unproven_gpu_completion != nullptr
                                                 && TestWaitFails(L"RENODX_TW_TEST_GPU_RELEASE_STALL", &releases)) {
    unproven_gpu_completion(owner, 0, value);
  }
#endif
  if (WaitForGpu(fence, event, value, timeout) || unproven_gpu_completion == nullptr) return;
  // Done or removed meanwhile: nothing to stop for.
  if (const uint64_t completed = fence->GetCompletedValue(); completed < value) {
    unproven_gpu_completion(owner, completed, value);
  }
}

// The game's GPU waits on a shared fence for values the helper that stopped will never signal: each of the helper's
// (even) signalled from the CPU once the game's own before it (odd) arrived, up to `value`. The game's queued work stays
// in order, and a CPU signal cannot queue behind the wait it frees. A CPU Signal is visible to GetCompletedValue at once
// (D3D12), so the loop never waits on its own signal. Woken by the fence (`event`, auto-reset: a wake only means "read
// the fence again") or by `game`'s end; no polling, no clock. True: the fence is at `value` (a removed device's reads all
// ones; its events fire). False, by *error: HRESULT_FROM_WIN32(ERROR_TIMEOUT), the fence did not move for `timeout`
// (INFINITE: no limit); S_OK, `game` ended first; else the Signal, registration or wait that failed.
template <typename Fence>
bool SignalAbandoned(Fence* fence, HANDLE event, HANDLE game, uint64_t value, DWORD timeout, HRESULT* error) {
  const std::array<HANDLE, 2> fence_or_game = {event, game};
  *error = S_OK;
  for (uint64_t completed = fence->GetCompletedValue(); completed < value; completed = fence->GetCompletedValue()) {
    if ((completed & 1u) != 0) {
      *error = fence->Signal(completed + 1);
      if (FAILED(*error)) return fence->GetCompletedValue() >= value;
      continue;
    }
    *error = fence->SetEventOnCompletion(completed + 1, event);
    if (FAILED(*error)) return fence->GetCompletedValue() >= value;
    switch (WaitForMultipleObjects(2, fence_or_game.data(), FALSE, timeout)) {
      case WAIT_OBJECT_0:
        break;
      case WAIT_OBJECT_0 + 1:
        return fence->GetCompletedValue() >= value;
      case WAIT_TIMEOUT:
        *error = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        return fence->GetCompletedValue() >= value;
      default:
        *error = HRESULT_FROM_WIN32(GetLastError());
        return fence->GetCompletedValue() >= value;
    }
  }
  return true;
}

// One set of the rescue (the helper's rescue mode and the lifetime test's stub): 2 s, then, while every set before it was
// freed (`unbounded`), one line through `late` and no limit: a GPU seconds behind (paging, a PC that slept) still gets
// there, and the game's end, its job or the addon's unload ends the process. After a failed set only the 2 s: a later
// set's signal can come only if the failed set's wait was already passed.
template <typename Fence, typename Late>
bool RescueSet(Fence* fence, HANDLE event, HANDLE game, uint64_t value, bool unbounded, const Late& late, HRESULT* error) {
  if (SignalAbandoned(fence, event, game, value, 2000, error)) return true;
  if (*error != HRESULT_FROM_WIN32(ERROR_TIMEOUT) || !unbounded) return false;
  late(fence->GetCompletedValue());
  return SignalAbandoned(fence, event, game, value, INFINITE, error);
}

}  // namespace twattila::dlaa_helper
