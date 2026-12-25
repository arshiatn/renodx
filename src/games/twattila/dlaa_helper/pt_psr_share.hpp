/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <shared_mutex>

namespace twattila::dlaa_helper {

// What the mirrors show (rt_pt_psr.hlsli u148 to u151: motion, normal and roughness, base colour, specular albedo) on its way from the ray
// tracing's device (RtScene12::EnsurePt makes the planes, DropPt lets them go, on the rays' worker) to Ray Reconstruction's (rr_psr.hpp, on
// the requests' thread): the planes' handles, which this owns, and their number, under one lock.
class PsrShare {
 public:
  static constexpr size_t COUNT = 4;
  using Handles = std::array<HANDLE, COUNT>;

  PsrShare() = default;
  PsrShare(const PsrShare&) = delete;
  PsrShare& operator=(const PsrShare&) = delete;
  ~PsrShare() { Set({}); }

  // New planes, or none ({}). Counted for the whole process: another scene's planes, after a lost device, never have an old number.
  void Set(const Handles& handles) {
    static std::atomic_uint64_t sets = 0;
    const std::unique_lock lock(mutex_);
    for (const HANDLE handle : handles_) {
      if (handle != nullptr) {
        CloseHandle(handle);
      }
    }
    handles_ = handles;
    number_ = (handles[0] != nullptr ? ++sets : 0);
  }

  // 0: no planes.
  [[nodiscard]] uint64_t Number() const {
    const std::shared_lock lock(mutex_);
    return number_;
  }

  // The planes opened on `device`; returns their number. One that does not open leaves all of `planes` empty.
  uint64_t Open(ID3D12Device* device, std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, COUNT>* planes) const {
    const std::shared_lock lock(mutex_);
    *planes = {};
    if (number_ == 0) return 0;
    for (size_t plane = 0; plane < COUNT; ++plane) {
      if (FAILED(device->OpenSharedHandle(handles_[plane], IID_PPV_ARGS((*planes)[plane].GetAddressOf())))) {
        *planes = {};
        break;
      }
    }
    return number_;
  }

 private:
  mutable std::shared_mutex mutex_;
  Handles handles_ = {};
  uint64_t number_ = 0;
};

}  // namespace twattila::dlaa_helper
