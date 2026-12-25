/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The D3D12 tests' passing resources, kept for the next pass. A committed resource made and freed for every pass waits each time
 * in the driver's memory manager (create, map, unmap, destroy): most of a test's time, with the card and the processor idle.
 * A resource counts as given back once the pool alone holds it; what comes out is as a new one is: zeros, in its first state.
 * For tests that wait for the card after every submit: a resource must be held until the work that uses it has run (as without the pool).
 */

#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include <d3d12.h>
#include <wrl/client.h>

namespace tw_test {

class ResourcePool {
 public:
  template <typename Type>
  using ComPtr = Microsoft::WRL::ComPtr<Type>;

  // An upload or readback buffer; it stays mapped, so a caller's own Map and Unmap cost nothing.
  ComPtr<ID3D12Resource> Buffer(ID3D12Device* device, uint64_t size, D3D12_HEAP_TYPE heap) {
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = (std::max<uint64_t>)(size, 256), .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    if (Kept* const found = GivenBack(desc, heap); found != nullptr) {
      std::memset(found->mapped, 0, desc.Width);
      return found->resource;
    }
    Kept made = {.desc = desc, .heap = heap};
    made.resource = Make(device, desc, heap, (heap == D3D12_HEAP_TYPE_UPLOAD) ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST);
    if (made.resource == nullptr || FAILED(made.resource->Map(0, nullptr, &made.mapped))) return nullptr;
    return Keep(std::move(made));
  }

  // A texture in COMMON that allows unordered access; one used before is cleared in `list`, which must run before it is read
  // elsewhere. The list's descriptor heaps are the pool's afterwards.
  ComPtr<ID3D12Resource> Texture(ID3D12Device* device, ID3D12GraphicsCommandList* list, const D3D12_RESOURCE_DESC& desc) {
    if (Kept* const found = GivenBack(desc, D3D12_HEAP_TYPE_DEFAULT); found != nullptr) {
      Clear(device, list, found->resource.Get(), desc);
      return found->resource;
    }
    Kept made = {.desc = desc, .heap = D3D12_HEAP_TYPE_DEFAULT};
    made.resource = Make(device, desc, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON);
    return (made.resource != nullptr) ? Keep(std::move(made)) : nullptr;
  }

  // The shader-visible heap of the pass being recorded: the one before must have run.
  ID3D12DescriptorHeap* Descriptors(ID3D12Device* device, UINT count) {
    if (count > descriptor_count_) {
      descriptor_count_ = (std::max)(count, 1024u);
      const D3D12_DESCRIPTOR_HEAP_DESC desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = descriptor_count_, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
      if (FAILED(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(descriptors_.ReleaseAndGetAddressOf())))) descriptor_count_ = 0;
    }
    return descriptors_.Get();
  }

  // The masks' samplers (rt_scene.hlsli AlphaPasses), all wrapping: the tests' masks have no other address mode.
  ID3D12DescriptorHeap* MaskSamplers(ID3D12Device* device) {
    const D3D12_DESCRIPTOR_HEAP_DESC desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, .NumDescriptors = 16, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    if (mask_samplers_ == nullptr && SUCCEEDED(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(mask_samplers_.GetAddressOf())))) {
      const D3D12_SAMPLER_DESC sampler = {.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR,
                                          .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                                          .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                                          .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                                          .MaxAnisotropy = 1,
                                          .ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER,
                                          .MaxLOD = D3D12_FLOAT32_MAX};
      D3D12_CPU_DESCRIPTOR_HANDLE handle = mask_samplers_->GetCPUDescriptorHandleForHeapStart();
      for (UINT index = 0; index < desc.NumDescriptors; ++index) {
        device->CreateSampler(&sampler, handle);
        handle.ptr += device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
      }
    }
    return mask_samplers_.Get();
  }

 private:
  struct Kept {
    D3D12_RESOURCE_DESC desc = {};
    D3D12_HEAP_TYPE heap = D3D12_HEAP_TYPE_DEFAULT;
    ComPtr<ID3D12Resource> resource;
    void* mapped = nullptr;
    uint64_t bytes = 0;
  };

  static bool Free(const Kept& kept) {
    kept.resource->AddRef();
    return kept.resource->Release() == 1;
  }

  // The newest: the others may leave when the room is needed.
  Kept* GivenBack(const D3D12_RESOURCE_DESC& desc, D3D12_HEAP_TYPE heap) {
    for (size_t index = kept_.size(); index-- > 0;) {
      Kept& kept = kept_[index];
      if (kept.heap == heap && kept.desc.Dimension == desc.Dimension && kept.desc.Width == desc.Width && kept.desc.Height == desc.Height && kept.desc.DepthOrArraySize == desc.DepthOrArraySize
          && kept.desc.MipLevels == desc.MipLevels && kept.desc.Format == desc.Format && kept.desc.Flags == desc.Flags && Free(kept)) {
        return &kept;
      }
    }
    return nullptr;
  }

  static ComPtr<ID3D12Resource> Make(ID3D12Device* device, const D3D12_RESOURCE_DESC& desc, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = heap};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  }

  // Past ROOM of resources nobody holds, on either side (the PC's memory, the card's), the longest kept go.
  ComPtr<ID3D12Resource> Keep(Kept made) {
    ComPtr<ID3D12Device> device;
    made.resource->GetDevice(IID_PPV_ARGS(&device));
    made.bytes = device->GetResourceAllocationInfo(0, 1, &made.desc).SizeInBytes;
    constexpr uint64_t ROOM = 1ull << 29;
    const bool on_card = made.heap == D3D12_HEAP_TYPE_DEFAULT;
    uint64_t idle = 0;
    for (size_t index = kept_.size(); index-- > 0;) {
      if ((kept_[index].heap == D3D12_HEAP_TYPE_DEFAULT) != on_card || !Free(kept_[index])) continue;
      idle += kept_[index].bytes;
      if (idle > ROOM) kept_.erase(kept_.begin() + static_cast<ptrdiff_t>(index));
    }
    kept_.push_back(std::move(made));
    return kept_.back().resource;
  }

  void Clear(ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* resource, const D3D12_RESOURCE_DESC& desc) {
    constexpr UINT CLEARS = 256;  // more than any test clears before a submit
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    if (clear_visible_ == nullptr) {
      D3D12_DESCRIPTOR_HEAP_DESC heap = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = CLEARS};
      device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&clear_hidden_));
      heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
      device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&clear_visible_));
    }
    const UINT place = clears_++ % CLEARS;
    D3D12_CPU_DESCRIPTOR_HANDLE hidden = clear_hidden_->GetCPUDescriptorHandleForHeapStart();
    D3D12_CPU_DESCRIPTOR_HANDLE visible = clear_visible_->GetCPUDescriptorHandleForHeapStart();
    D3D12_GPU_DESCRIPTOR_HANDLE on_card = clear_visible_->GetGPUDescriptorHandleForHeapStart();
    hidden.ptr += size_t{place} * step;
    visible.ptr += size_t{place} * step;
    on_card.ptr += uint64_t{place} * step;
    device->CreateUnorderedAccessView(resource, nullptr, nullptr, hidden);
    device->CreateUnorderedAccessView(resource, nullptr, nullptr, visible);
    list->SetDescriptorHeaps(1, clear_visible_.GetAddressOf());
    if (desc.Format == DXGI_FORMAT_R32G32B32A32_UINT || desc.Format == DXGI_FORMAT_R32_UINT || desc.Format == DXGI_FORMAT_R16_UINT || desc.Format == DXGI_FORMAT_R8_UINT) {
      constexpr UINT ZERO[4] = {};
      list->ClearUnorderedAccessViewUint(on_card, hidden, resource, ZERO, 0, nullptr);
    } else {
      constexpr float ZERO[4] = {};
      list->ClearUnorderedAccessViewFloat(on_card, hidden, resource, ZERO, 0, nullptr);
    }
    // Written as COMMON's promoted state; back, so that whatever comes next starts as on a new texture.
    const D3D12_RESOURCE_BARRIER back = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                         .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS, .StateAfter = D3D12_RESOURCE_STATE_COMMON}};
    list->ResourceBarrier(1, &back);
  }

  std::vector<Kept> kept_;
  ComPtr<ID3D12DescriptorHeap> descriptors_;
  ComPtr<ID3D12DescriptorHeap> mask_samplers_;
  UINT descriptor_count_ = 0;
  ComPtr<ID3D12DescriptorHeap> clear_hidden_;
  ComPtr<ID3D12DescriptorHeap> clear_visible_;
  UINT clears_ = 0;
};

}  // namespace tw_test
