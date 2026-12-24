/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <climits>

namespace twattila {

// The compute stage's shader and the slots a pass of the addon binds (t0 on: `VIEWS`; b0 on: `CONSTANTS`; u0 on: `UAVS`; s0 on: `SAMPLERS`): the
// game's kept while this lives and put back after (the unordered access view first: D3D11 drops a view of a resource
// still bound for writing). ComPtrs: an early return leaks nothing.
template <UINT VIEWS, UINT CONSTANTS, UINT UAVS = 1, UINT SAMPLERS = 1>
class ComputeBindings {
 public:
  explicit ComputeBindings(ID3D11DeviceContext* native) : native_(native) {
    native->CSGetShader(shader_.GetAddressOf(), nullptr, nullptr);
    for (UINT slot = 0; slot < VIEWS; ++slot) native->CSGetShaderResources(slot, 1, views_[slot].GetAddressOf());
    for (UINT slot = 0; slot < CONSTANTS; ++slot) native->CSGetConstantBuffers(slot, 1, constants_[slot].GetAddressOf());
    for (UINT slot = 0; slot < UAVS; ++slot) native->CSGetUnorderedAccessViews(slot, 1, uavs_[slot].GetAddressOf());
    for (UINT slot = 0; slot < SAMPLERS; ++slot) native->CSGetSamplers(slot, 1, samplers_[slot].GetAddressOf());
  }
  ~ComputeBindings() {
    constexpr UINT KEEP_COUNT = UINT_MAX;
    native_->CSSetShader(shader_.Get(), nullptr, 0);
    for (UINT slot = 0; slot < UAVS; ++slot) native_->CSSetUnorderedAccessViews(slot, 1, uavs_[slot].GetAddressOf(), &KEEP_COUNT);
    for (UINT slot = 0; slot < VIEWS; ++slot) native_->CSSetShaderResources(slot, 1, views_[slot].GetAddressOf());
    for (UINT slot = 0; slot < CONSTANTS; ++slot) native_->CSSetConstantBuffers(slot, 1, constants_[slot].GetAddressOf());
    for (UINT slot = 0; slot < SAMPLERS; ++slot) native_->CSSetSamplers(slot, 1, samplers_[slot].GetAddressOf());
  }
  ComputeBindings(const ComputeBindings&) = delete;
  ComputeBindings& operator=(const ComputeBindings&) = delete;

 private:
  ID3D11DeviceContext* native_;
  Microsoft::WRL::ComPtr<ID3D11ComputeShader> shader_;
  std::array<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>, VIEWS> views_;
  std::array<Microsoft::WRL::ComPtr<ID3D11Buffer>, CONSTANTS> constants_;
  std::array<Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView>, UAVS> uavs_;
  std::array<Microsoft::WRL::ComPtr<ID3D11SamplerState>, SAMPLERS> samplers_;
};

}  // namespace twattila
