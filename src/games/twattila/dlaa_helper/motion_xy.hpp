/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>

#include "motion_xy.h"     // dxc -Fh (build.ps1)
#include "motion_xy_11.h"  // fxc -Fh (build.ps1)

// The add-on's 32-bit motion arrives as R32G32B32A32_FLOAT, xy used: D3D11 shares no R32G32_FLOAT by NT handle
// (dlaa_bridge.hpp Prepare). Each consumer copies its xy into an R32G32_FLOAT texture of its own device before it reads
// them, the format NVIDIA lists [NV: DLSS Programming Guide 310.9.16 3.3, 3.6.1 "RG32_FLOAT or RG16_FLOAT"; DLSS-RR
// Integration Guide 3.4.6]. [OURS: one copy per consumer's device (DLSS on D3D11; Ray Reconstruction, FSR and frame
// generation on D3D12 devices of their own): each runs after its own wait for the add-on's fence, so no device waits for
// another.] Any other format passes as it is (Motion() is the shared texture).
namespace twattila::dlaa_helper {

using Microsoft::WRL::ComPtr;

// D3D12: made at a set's open; Record on the consumer's list before its reads, both textures in COMMON before and after.
class MotionXy {
 public:
  // False: the copy could not be made (no memory): Motion() is `shared`, which the consumer may refuse.
  bool Open(ID3D12Device* device, ID3D12Resource* shared) {
    Close();
    shared_ = shared;
    if (shared == nullptr || shared->GetDesc().Format != DXGI_FORMAT_R32G32B32A32_FLOAT) return true;
    D3D12_RESOURCE_DESC desc = shared->GetDesc();
    desc.Alignment = 0;
    desc.Format = DXGI_FORMAT_R32G32_FLOAT;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {.CS = {.pShaderBytecode = MOTION_XY, .BytecodeLength = sizeof(MOTION_XY)}};
    const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 2,
                                                  .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    if (FAILED(device->CreateRootSignature(0, MOTION_XY, sizeof(MOTION_XY), IID_PPV_ARGS(root_.GetAddressOf())))
        || FAILED(device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(pipeline_.GetAddressOf())))
        || FAILED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(heap_.GetAddressOf())))
        || FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr,
                                                  IID_PPV_ARGS(xy_.GetAddressOf())))) {
      Close();
      shared_ = shared;
      return false;
    }
    D3D12_CPU_DESCRIPTOR_HANDLE place = heap_->GetCPUDescriptorHandleForHeapStart();
    device->CreateShaderResourceView(shared, nullptr, place);
    place.ptr += device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    device->CreateUnorderedAccessView(xy_.Get(), nullptr, nullptr, place);
    width_ = static_cast<UINT>(desc.Width);
    height_ = desc.Height;
    return true;
  }

  void Close() {
    shared_ = nullptr;
    root_.Reset();
    pipeline_.Reset();
    heap_.Reset();
    xy_.Reset();
  }

  // What the consumer reads: the R32G32_FLOAT copy, else the shared texture.
  ID3D12Resource* Motion() const { return xy_ ? xy_.Get() : shared_; }

  // The copy on `list` (direct or compute); it sets its own heap, root signature and pipeline.
  void Record(ID3D12GraphicsCommandList* list) const {
    if (!xy_) return;
    const auto transition = [](ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
      return D3D12_RESOURCE_BARRIER{.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                    .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                   .StateBefore = before, .StateAfter = after}};
    };
    std::array<D3D12_RESOURCE_BARRIER, 2> barriers = {
        transition(shared_, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
        transition(xy_.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS)};
    list->ResourceBarrier(2, barriers.data());
    ID3D12DescriptorHeap* heaps[] = {heap_.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root_.Get());
    list->SetPipelineState(pipeline_.Get());
    list->SetComputeRootDescriptorTable(0, heap_->GetGPUDescriptorHandleForHeapStart());
    list->Dispatch((width_ + 7) / 8, (height_ + 7) / 8, 1);
    barriers = {transition(shared_, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON),
                transition(xy_.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON)};
    list->ResourceBarrier(2, barriers.data());
  }

 private:
  ID3D12Resource* shared_ = nullptr;  // the consumer's (it holds it)
  ComPtr<ID3D12RootSignature> root_;
  ComPtr<ID3D12PipelineState> pipeline_;
  ComPtr<ID3D12DescriptorHeap> heap_;
  ComPtr<ID3D12Resource> xy_;
  UINT width_ = 0;
  UINT height_ = 0;
};

// D3D11 (DLSS Super Resolution's device): the same copy on its immediate context.
class MotionXy11 {
 public:
  bool Open(ID3D11Device* device, ID3D11Texture2D* shared) {
    Close();
    shared_ = shared;
    if (shared == nullptr) return true;
    D3D11_TEXTURE2D_DESC desc = {};
    shared->GetDesc(&desc);
    if (desc.Format != DXGI_FORMAT_R32G32B32A32_FLOAT) return true;
    desc.Format = DXGI_FORMAT_R32G32_FLOAT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    desc.MiscFlags = 0;
    if (FAILED(device->CreateComputeShader(MOTION_XY_11, sizeof(MOTION_XY_11), nullptr, shader_.GetAddressOf()))
        || FAILED(device->CreateTexture2D(&desc, nullptr, xy_.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(shared, nullptr, source_.GetAddressOf()))
        || FAILED(device->CreateUnorderedAccessView(xy_.Get(), nullptr, target_.GetAddressOf()))) {
      Close();
      shared_ = shared;
      return false;
    }
    width_ = desc.Width;
    height_ = desc.Height;
    return true;
  }

  void Close() {
    shared_ = nullptr;
    shader_.Reset();
    xy_.Reset();
    source_.Reset();
    target_.Reset();
  }

  ID3D11Texture2D* Motion() const { return xy_ ? xy_.Get() : shared_; }

  // The copy on `context`, its compute bindings left empty.
  void Record(ID3D11DeviceContext* context) const {
    if (!xy_) return;
    context->CSSetShader(shader_.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 1, source_.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, target_.GetAddressOf(), nullptr);
    context->Dispatch((width_ + 7) / 8, (height_ + 7) / 8, 1);
    ID3D11ShaderResourceView* const no_source = nullptr;
    ID3D11UnorderedAccessView* const no_target = nullptr;
    context->CSSetShaderResources(0, 1, &no_source);
    context->CSSetUnorderedAccessViews(0, 1, &no_target, nullptr);
    context->CSSetShader(nullptr, nullptr, 0);
  }

 private:
  ID3D11Texture2D* shared_ = nullptr;  // the caller's (it holds it)
  ComPtr<ID3D11ComputeShader> shader_;
  ComPtr<ID3D11Texture2D> xy_;
  ComPtr<ID3D11ShaderResourceView> source_;
  ComPtr<ID3D11UnorderedAccessView> target_;
  UINT width_ = 0;
  UINT height_ = 0;
};

}  // namespace twattila::dlaa_helper
