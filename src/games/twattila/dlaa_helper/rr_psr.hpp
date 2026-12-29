/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <format>
#include <span>

#include <include/reshade.hpp>

#include "./pt_psr_share.hpp"
#include "rr_psr.h"  // dxc -Fh (build.ps1)

namespace twattila::dlaa_helper {

using Microsoft::WRL::ComPtr;

namespace internal {

inline D3D12_RESOURCE_BARRIER FromCommon(ID3D12Resource* resource, D3D12_RESOURCE_STATES after) {
  return {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
          .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = D3D12_RESOURCE_STATE_COMMON,
                         .StateAfter = after}};
}

// FromCommon's barriers the other way round.
inline void BackToCommon(std::span<D3D12_RESOURCE_BARRIER> barriers) {
  for (D3D12_RESOURCE_BARRIER& barrier : barriers) {
    barrier.Transition.StateBefore = barrier.Transition.StateAfter;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COMMON;
  }
}

// Whether a pass can read the textures it writes: optional in D3D12 for the guides' formats.
inline bool LoadsTyped(ID3D12Device* device, std::span<ID3D12Resource* const> textures) {
  return std::ranges::all_of(textures, [&](ID3D12Resource* texture) {
    D3D12_FEATURE_DATA_FORMAT_SUPPORT support = {.Format = texture->GetDesc().Format};
    return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support)))
           && (support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD) != 0;
  });
}

}  // namespace internal

// The hand-over of what the mirrors show (rr_psr.hlsl) on Ray Reconstruction's device. Its owner (rr_d3d12.hpp) has waited for its own GPU
// work before Open and Close, and for the slot's before Record.
class RrPsr {
 public:
  // The paths' frame of a request without any: nothing is painted.
  static constexpr uint32_t NO_FRAME = UINT32_MAX;

  struct Inputs {
    ID3D12Resource* motion = nullptr;  // what NVIDIA would read: the owner's copy, or the add-on's share itself
    ID3D12Resource* shared_motion = nullptr;
    ID3D12Resource* normals = nullptr;
    ID3D12Resource* roughness = nullptr;
    ID3D12Resource* diffuse_albedo = nullptr;
    ID3D12Resource* specular_albedo = nullptr;
  };

  // Whether `share` holds other planes than those opened here (Open next, once nothing reads these any more).
  [[nodiscard]] bool Stale(const PsrShare* share) const { return !refused_ && (share != nullptr ? share->Number() : 0) != number_; }

  // The share's planes, or none: the paths may bring them any frame. Planes that do not open are not tried again, the next ones are.
  void Open(ID3D12Device* device, const PsrShare* share) {
    planes_ = {};
    number_ = (share != nullptr ? share->Open(device, &planes_) : 0);
    if (number_ != 0 && !planes_[0]) {
      reshade::log::message(reshade::log::level::warning,
                            "[TW DLAA helper] Ray Reconstruction could not open what the mirrors show: they keep their own surfaces' guides.");
    }
  }

  void Close() {
    planes_ = {};
    number_ = 0;
    motion_.Reset();
  }

  // The mirrors' pixels of the `width` x `height` rect painted on `list` (it sets its own heap, root signature and pipeline), every texture
  // in COMMON before and after; `slot` is the list's, `frame` the one whose paths the picture shows. Returns the motion NVIDIA reads: the
  // add-on's share is never written, for frame generation reads it too.
  ID3D12Resource* Record(ID3D12Device* device, ID3D12GraphicsCommandList* list, size_t slot, uint32_t frame, UINT width, UINT height, const Inputs& inputs) {
#if defined(CONTROL_PSR_NONE_IS_A_FAULT)
    refused_ = refused_ || !planes_[0];  // tests only
#endif
    if (!planes_[0] || refused_ || frame == NO_FRAME) return inputs.motion;
    if (!pipeline_) {
      const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {.CS = {.pShaderBytecode = RR_PSR, .BytecodeLength = sizeof(RR_PSR)}};
      const D3D12_DESCRIPTOR_HEAP_DESC heap = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = SLOT_VIEWS * HEAP_SLOTS,
                                               .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
      if (!internal::LoadsTyped(device, std::array{inputs.normals, inputs.roughness, inputs.diffuse_albedo, inputs.specular_albedo})
          || FAILED(device->CreateRootSignature(0, RR_PSR, sizeof(RR_PSR), IID_PPV_ARGS(root_.ReleaseAndGetAddressOf())))
          || FAILED(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(heap_.ReleaseAndGetAddressOf())))
          || FAILED(device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(pipeline_.ReleaseAndGetAddressOf())))) {
        return Refuse(inputs.motion);
      }
    }
    const bool shared = inputs.motion == inputs.shared_motion;
    if (shared && !motion_) {
      D3D12_RESOURCE_DESC desc = inputs.motion->GetDesc();
      desc.Alignment = 0;
      desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
      desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
      const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
      if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr,
                                                 IID_PPV_ARGS(motion_.GetAddressOf())))) {
        return Refuse(inputs.motion);
      }
    }
    ID3D12Resource* const motion = (shared ? motion_.Get() : inputs.motion);
    if (shared) {
      std::array barriers = {internal::FromCommon(inputs.motion, D3D12_RESOURCE_STATE_COPY_SOURCE), internal::FromCommon(motion, D3D12_RESOURCE_STATE_COPY_DEST)};
      list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
      list->CopyResource(motion, inputs.motion);
      internal::BackToCommon(barriers);
      list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    }
    const std::array<ID3D12Resource*, 5> written = {motion, inputs.normals, inputs.roughness, inputs.diffuse_albedo, inputs.specular_albedo};
    static_assert(SLOT_VIEWS == PsrShare::COUNT + std::tuple_size_v<decltype(written)>);
    std::array<D3D12_RESOURCE_BARRIER, SLOT_VIEWS> barriers = {};
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    const SIZE_T first = SIZE_T{slot} * SLOT_VIEWS * step;
    D3D12_CPU_DESCRIPTOR_HANDLE place = {.ptr = heap_->GetCPUDescriptorHandleForHeapStart().ptr + first};
    for (size_t plane = 0; plane < PsrShare::COUNT; ++plane, place.ptr += step) {
      device->CreateShaderResourceView(planes_[plane].Get(), nullptr, place);
      barriers[plane] = internal::FromCommon(planes_[plane].Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }
    for (size_t index = 0; index < written.size(); ++index, place.ptr += step) {
      device->CreateUnorderedAccessView(written[index], nullptr, nullptr, place);
      barriers[PsrShare::COUNT + index] = internal::FromCommon(written[index], D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    }
    list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    ID3D12DescriptorHeap* heaps[] = {heap_.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root_.Get());
    list->SetPipelineState(pipeline_.Get());
#if defined(CONTROL_PSR_FRAME_BEFORE)
    --frame;  // tests only
#endif
    // rt_pt_psr.hlsli PT_PSR_STAMP.
    const std::array<uint32_t, 3> constants = {std::bit_cast<uint32_t>(static_cast<float>((frame & 0x7FFFFFu) + 1u)), width, height};
    list->SetComputeRoot32BitConstants(0, static_cast<UINT>(constants.size()), constants.data(), 0);
    list->SetComputeRootDescriptorTable(1, {.ptr = heap_->GetGPUDescriptorHandleForHeapStart().ptr + first});
    list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    internal::BackToCommon(barriers);
    list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    return motion;
  }

  static constexpr UINT HEAP_SLOTS = 3;  // the owner's lists in flight

#if __has_include("rt_recorder_build.h")
  // Tests: the planes it reads (rr_pictures.hpp).
  [[nodiscard]] const auto& TestPlanes() const { return planes_; }
#endif

 private:
  static constexpr UINT SLOT_VIEWS = 9;

  // For this device's life.
  ID3D12Resource* Refuse(ID3D12Resource* motion) {
    refused_ = true;
    reshade::log::message(reshade::log::level::warning,
                          std::format("[TW DLAA helper] Ray Reconstruction's pass for what the mirrors show could not be made (its {}): they keep "
                                      "their own surfaces' guides.",
                                      (pipeline_ ? "motion texture" : "pipeline"))
                              .c_str());
    return motion;
  }

  std::array<ComPtr<ID3D12Resource>, PsrShare::COUNT> planes_;
  uint64_t number_ = 0;            // the planes' (PsrShare; 0: none)
  bool refused_ = false;
  ComPtr<ID3D12Resource> motion_;  // the share's motion with the mirrors' over it, where the owner has no copy of it
  ComPtr<ID3D12RootSignature> root_;
  ComPtr<ID3D12PipelineState> pipeline_;
  ComPtr<ID3D12DescriptorHeap> heap_;
};

}  // namespace twattila::dlaa_helper
