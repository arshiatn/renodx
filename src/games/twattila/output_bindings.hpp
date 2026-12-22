/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <climits>

#include "./bound_slots.hpp"

// What a compute pass of the addon in the game's live state takes off first and puts back last (compute_bindings.hpp: the
// compute stage's own slots).
namespace twattila {

// The predicate off while this lives (it skips dispatches, clears, copies and updates as it skips draws: D3D11.3
// functional spec, predicated rendering), then back.
class PredicateOff {
 public:
  explicit PredicateOff(ID3D11DeviceContext* native) : native_(native) {
    native->GetPredication(predicate_.GetAddressOf(), &value_);
    if (predicate_) {
      native->SetPredication(nullptr, FALSE);
    }
  }
  ~PredicateOff() {
    if (predicate_) {
      native_->SetPredication(predicate_.Get(), value_);
    }
  }
  PredicateOff(const PredicateOff&) = delete;
  PredicateOff& operator=(const PredicateOff&) = delete;

 private:
  ID3D11DeviceContext* native_;
  Microsoft::WRL::ComPtr<ID3D11Predicate> predicate_;
  BOOL value_ = FALSE;
};

// How many unordered access slots the device has, in the compute stage and beside the render targets.
inline UINT UavSlots(ID3D11DeviceContext* native) {
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  return (device->GetFeatureLevel() >= D3D_FEATURE_LEVEL_11_1) ? D3D11_1_UAV_SLOT_COUNT : D3D11_PS_CS_UAV_REGISTER_COUNT;
}

// Views' counters kept as they are, at a Set call.
constexpr std::array<UINT, D3D11_1_UAV_SLOT_COUNT> KEEP_COUNTS = [] {
  std::array<UINT, D3D11_1_UAV_SLOT_COUNT> counts = {};
  counts.fill(UINT_MAX);
  return counts;
}();

// The render targets, the depth-stencil view and the output unordered access views off while this lives, then back.
class OutputsOff {
 public:
  explicit OutputsOff(ID3D11DeviceContext* native) : native_(native) {
    native->OMGetRenderTargets(static_cast<UINT>(targets_.size()), targets_.data(), depth_.GetAddressOf());
    for (UINT slot = 0; slot < targets_.size(); ++slot) {
      if (targets_[slot] != nullptr) {
        count_ = slot + 1;
      }
    }
    // The views' slots follow the targets' (D3D11 refuses a set whose two parts overlap).
    uav_slots_ = UavSlots(native) - count_;
    native->OMGetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, count_, uav_slots_, uavs_.data());
    native->OMSetRenderTargets(0, nullptr, nullptr);
  }
  ~OutputsOff() {
    if (std::ranges::any_of(uavs_, [](const auto* view) { return view != nullptr; })) {
      native_->OMSetRenderTargetsAndUnorderedAccessViews(count_, targets_.data(), depth_.Get(), count_, uav_slots_, uavs_.data(),
                                                         KEEP_COUNTS.data());
    } else {
      native_->OMSetRenderTargets(count_, targets_.data(), depth_.Get());
    }
  }
  OutputsOff(const OutputsOff&) = delete;
  OutputsOff& operator=(const OutputsOff&) = delete;

 private:
  ID3D11DeviceContext* native_;
  BoundSlots<ID3D11RenderTargetView, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets_;
  Microsoft::WRL::ComPtr<ID3D11DepthStencilView> depth_;
  BoundSlots<ID3D11UnorderedAccessView, D3D11_1_UAV_SLOT_COUNT> uavs_;
  UINT count_ = 0;
  UINT uav_slots_ = 0;
};

}  // namespace twattila
