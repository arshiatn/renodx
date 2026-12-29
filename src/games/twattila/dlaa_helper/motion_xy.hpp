/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>
#include <d3d11.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <climits>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <utility>

#include <include/reshade.hpp>

#include "motion_xy.h"     // dxc -Fh (build.ps1)
#include "motion_xy_11.h"  // fxc -Fh (build.ps1)

// The add-on's 32-bit motion arrives as R32G32B32A32_FLOAT, xy used: D3D11 shares no R32G32_FLOAT by NT handle
// (dlaa_bridge.hpp Prepare). With the view depth's change in z for NRD (RT_SCENE_MOTION_DEPTH) 16-bit motion has four channels too,
// R16G16B16A16_FLOAT. Each consumer copies its xy into an R32G32_FLOAT (R16G16_FLOAT) texture of its own device before it reads
// them, the format NVIDIA lists [NV: DLSS Programming Guide 310.9.16 3.3, 3.6.1 "RG32_FLOAT or RG16_FLOAT"; DLSS-RR
// Integration Guide 3.4.6; DLSS-G: ProgrammingGuideDLSS_G.md :267, DLSS-SR's requirements; Intel: xess_sr_developer_guide_english.md:372]
// [OURS OP-216: of R16G16B16A16_FLOAT too, which NVIDIA's RTXPT hands on itself (MotionDirect): so what an upscaler reads does not hang on
// whether rays are traced]. [OURS OP-216: one copy per consumer's
// device (DLSS on D3D11; Ray Reconstruction and frame generation on D3D12 devices of their own): each runs after its own
// wait for the add-on's fence, so no device waits for another.] DLSS and Ray Reconstruction get the render rect alone, the
// area they read [NV: DLSS PG 310.9.16 :925-930, InRenderSubrectDimensions "the area of the input buffer to use for the
// current frame", its base 0 here], DLSS's frame generation the extent it is told [NV: ProgrammingGuideDLSS_G.md :710];
// FSR's and XeSS's upscalers the drawn part, their frame generations the whole texture (WHOLE). The copy is made at its consumer's first run
// (R16G16_FLOAT when R32G32_FLOAT cannot be made) and let go with its feature. A format with two channels passes as it is. The heat haze's field (Shared::fg_haze) goes to FSR's frame generation the same way, its
// R16G16B16A16_FLOAT's xy as R16G16_FLOAT.
namespace twattila::dlaa_helper {

using Microsoft::WRL::ComPtr;

namespace internal {

inline bool HasFourChannels(DXGI_FORMAT format) {
  return format == DXGI_FORMAT_R32G32B32A32_FLOAT || format == DXGI_FORMAT_R16G16B16A16_FLOAT;
}

// A test switch: `name` set to 1 (its caller keeps the answer for the process).
inline bool SwitchOn(const wchar_t* name) {
  std::array<wchar_t, 2> value = {};
  return GetEnvironmentVariableW(name, value.data(), static_cast<DWORD>(value.size())) == 1 && value[0] == L'1';
}

// RENODX_TW_TEST_MOTION_PROBE=1 (tests only): each copy's texels at its rect's corners, read back at its next Record (a
// test waits for every answer before its next request) and logged.
inline bool MotionProbe() {
  static const bool on = SwitchOn(L"RENODX_TW_TEST_MOTION_PROBE");
  return on;
}

// RENODX_TW_TEST_MOTION_FULL_COPY=1 (tests only): every copy over the whole texture, the render rect's control
// (tw_motion_precision: DLSS's and Ray Reconstruction's output the same either way).
inline bool MotionFullCopy() {
  static const bool on = SwitchOn(L"RENODX_TW_TEST_MOTION_FULL_COPY");
  return on;
}

// RENODX_TW_TEST_MOTION_DIRECT=1 (tests only, R-2381 D): DLSS and Ray Reconstruction read the four-channel share itself, no
// copy (tw_motion_precision's direct arm: the same output). [OURS: against the guide's words, "must be sent ... RG32_FLOAT or
// RG16_FLOAT" (DLSS PG 310.9.16 3.6.1); for it: 3.3 "should handle most input buffer formats", and NVIDIA's RTXPT hands both an
// RGBA16F motion (Sample.cpp:3713-3718, RenderTargets.cpp:76-79). No source of NVIDIA's hands on R32G32B32A32_FLOAT.]
inline bool MotionDirect() {
  static const bool on = SwitchOn(L"RENODX_TW_TEST_MOTION_DIRECT");
  return on;
}

// The render rect's corners (its top-left `width` x `height`), the probe's texels in its line's order.
inline std::array<std::array<UINT, 2>, 4> Corners(UINT width, UINT height) {
  return {{{0, 0}, {width - 1, 0}, {0, height - 1}, {width - 1, height - 1}}};
}

// The probe's line: each corner's x and y words.
inline void LogProbe(const char* api, const std::array<UINT, 2>& size, const std::array<uint32_t, 8>& words) {
  std::string line = std::format("[TW DLAA helper] Test: the {} motion copy's corners of {} x {}:", api, size[0], size[1]);
  for (size_t corner = 0; corner < 4; ++corner) {
    line += std::format(" 0x{:08X} 0x{:08X}", words[corner * 2], words[(corner * 2) + 1]);
  }
  reshade::log::message(reshade::log::level::info, line.c_str());
}

}  // namespace internal

// D3D12 (Ray Reconstruction, frame generation): Open at a set's open (nothing made); Record makes the copy at its first
// run; Release lets it go with the consumer's feature, Close with the set (both after the consumer's GPU wait).
class MotionXy {
 public:
  static constexpr UINT WHOLE = UINT_MAX;  // Record's rect: the whole texture

  // `name`: the copy's in the log.
  void Open(ID3D12Device* device, ID3D12Resource* shared, const char* name = "motion") {
    Close();
    device_ = device;
    shared_ = shared;
    name_ = name;
    if (shared != nullptr) {
      const D3D12_RESOURCE_DESC desc = shared->GetDesc();
      copies_ = internal::HasFourChannels(desc.Format);
      size_ = {static_cast<UINT>(desc.Width), desc.Height};
    }
  }

  void Release() {
    if (xy_) {
      reshade::log::message(reshade::log::level::info, std::format("[TW DLAA helper] The D3D12 {} copy let go.", name_).c_str());
    }
    root_.Reset();
    pipeline_.Reset();
    heap_.Reset();
    xy_.Reset();
    probe_.Reset();
    probe_pending_ = false;
  }

  void Close() {
    Release();
    device_ = nullptr;
    shared_ = nullptr;
    copies_ = false;
    refused_ = false;
    size_ = {};
  }

  // The copy of the rect the consumer reads this frame (`width` x `height` at the top-left, at most the texture) on `list`
  // (direct or compute; it sets its own heap, root signature and pipeline), both textures in COMMON before and after.
  // Returns what the consumer reads: the copy, else the share (no copy needed, or it could not be made: said once).
  ID3D12Resource* Record(ID3D12GraphicsCommandList* list, UINT width, UINT height) {
    if (!copies_ || refused_) return shared_;
    if (internal::MotionFullCopy()) {
      width = WHOLE;
      height = WHOLE;
    }
    width = std::min(width, size_[0]);
    height = std::min(height, size_[1]);
    if (!xy_) {
      D3D12_RESOURCE_DESC desc = shared_->GetDesc();
      desc.Alignment = 0;
      desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
      desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
      const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
      const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {.CS = {.pShaderBytecode = MOTION_XY, .BytecodeLength = sizeof(MOTION_XY)}};
      const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 2,
                                                    .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
      const bool made = SUCCEEDED(device_->CreateRootSignature(0, MOTION_XY, sizeof(MOTION_XY), IID_PPV_ARGS(root_.GetAddressOf())))
                        && SUCCEEDED(device_->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(pipeline_.GetAddressOf())))
                        && SUCCEEDED(device_->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(heap_.GetAddressOf())));
      // R32G32_FLOAT, else R16G16_FLOAT (short of memory): the consumer keeps this set's motion, at 16 bits, instead of
      // none (NVIDIA takes no R32G32B32A32_FLOAT motion).
      const bool wide = desc.Format == DXGI_FORMAT_R32G32B32A32_FLOAT;
      for (const DXGI_FORMAT format : {(wide ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R16G16_FLOAT), DXGI_FORMAT_R16G16_FLOAT}) {
        desc.Format = format;
        if (!made || SUCCEEDED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr,
                                                                IID_PPV_ARGS(xy_.GetAddressOf())))) {
          break;
        }
      }
      if (!xy_) {
        Release();
        refused_ = true;
        reshade::log::message(reshade::log::level::warning,
                              std::format("[TW DLAA helper] The D3D12 {} copy could not be made{}", name_,
                                          (wide ? ": the shared R32G32B32A32_FLOAT goes as it is (NVIDIA takes R32G32_FLOAT or R16G16_FLOAT motion)." : "."))
                                  .c_str());
        return shared_;
      }
      D3D12_CPU_DESCRIPTOR_HANDLE place = heap_->GetCPUDescriptorHandleForHeapStart();
      device_->CreateShaderResourceView(shared_, nullptr, place);
      place.ptr += device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
      device_->CreateUnorderedAccessView(xy_.Get(), nullptr, nullptr, place);
      reshade::log::message(reshade::log::level::info,
                            std::format("[TW DLAA helper] The D3D12 {} copy made: {} {} x {}.", name_,
                                        (desc.Format == DXGI_FORMAT_R32G32_FLOAT ? "R32G32_FLOAT" : "R16G16_FLOAT"), desc.Width, desc.Height)
                                .c_str());
    }
    constexpr UINT PROBE_PITCH = D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
    if (std::exchange(probe_pending_, false)) {
      std::array<uint32_t, 8> words = {};
      if (void* mapped = nullptr; SUCCEEDED(probe_->Map(0, nullptr, &mapped))) {
        for (size_t corner = 0; corner < 4; ++corner) {
          std::memcpy(&words[corner * 2], static_cast<const uint8_t*>(mapped) + (corner * PROBE_PITCH), 8);
        }
        probe_->Unmap(0, nullptr);
      }
      internal::LogProbe("D3D12", probe_size_, words);
    }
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
    list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    barriers = {transition(shared_, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON),
                transition(xy_.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON)};
    list->ResourceBarrier(2, barriers.data());
    if (internal::MotionProbe() && xy_->GetDesc().Format == DXGI_FORMAT_R32G32_FLOAT) {
      const D3D12_HEAP_PROPERTIES readback = {.Type = D3D12_HEAP_TYPE_READBACK};
      const D3D12_RESOURCE_DESC buffer = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = 4 * PROBE_PITCH, .Height = 1,
                                          .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1},
                                          .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
      if (probe_ || SUCCEEDED(device_->CreateCommittedResource(&readback, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COPY_DEST,
                                                               nullptr, IID_PPV_ARGS(probe_.GetAddressOf())))) {
        barriers[0] = transition(xy_.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->ResourceBarrier(1, barriers.data());
        const D3D12_TEXTURE_COPY_LOCATION source = {.pResource = xy_.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
                                                    .SubresourceIndex = 0};
        const auto corners = internal::Corners(width, height);
        for (UINT corner = 0; corner < 4; ++corner) {
          const D3D12_TEXTURE_COPY_LOCATION destination = {
              .pResource = probe_.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
              .PlacedFootprint = {.Offset = corner * PROBE_PITCH,
                                  .Footprint = {.Format = DXGI_FORMAT_R32G32_FLOAT, .Width = 1, .Height = 1, .Depth = 1,
                                                .RowPitch = D3D12_TEXTURE_DATA_PITCH_ALIGNMENT}}};
          const auto& [x, y] = corners[corner];
          const D3D12_BOX box = {.left = x, .top = y, .front = 0, .right = x + 1, .bottom = y + 1, .back = 1};
          list->CopyTextureRegion(&destination, 0, 0, 0, &source, &box);
        }
        barriers[0] = transition(xy_.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
        list->ResourceBarrier(1, barriers.data());
        probe_size_ = {width, height};
        probe_pending_ = true;
      }
    }
    return xy_.Get();
  }

 private:
  ID3D12Device* device_ = nullptr;    // the consumer's (it holds it)
  ID3D12Resource* shared_ = nullptr;  // likewise
  bool copies_ = false;               // the share has four channels
  bool refused_ = false;              // its making failed on this set (said once)
  std::array<UINT, 2> size_ = {};     // the share's
  const char* name_ = "motion";
  ComPtr<ID3D12RootSignature> root_;
  ComPtr<ID3D12PipelineState> pipeline_;
  ComPtr<ID3D12DescriptorHeap> heap_;
  ComPtr<ID3D12Resource> xy_;
  ComPtr<ID3D12Resource> probe_;  // MotionProbe's readback
  std::array<UINT, 2> probe_size_ = {};
  bool probe_pending_ = false;
};

// D3D11 (DLSS Super Resolution's device): the same copy on its immediate context.
class MotionXy11 {
 public:
  void Open(ID3D11Device* device, ID3D11Texture2D* shared) {
    Close();
    device_ = device;
    shared_ = shared;
    if (shared != nullptr) {
      D3D11_TEXTURE2D_DESC desc = {};
      shared->GetDesc(&desc);
      copies_ = internal::HasFourChannels(desc.Format);
      size_ = {desc.Width, desc.Height};
    }
  }

  void Release() {
    if (xy_) {
      reshade::log::message(reshade::log::level::info, "[TW DLAA helper] The D3D11 motion copy let go.");
    }
    shader_.Reset();
    xy_.Reset();
    source_.Reset();
    target_.Reset();
    probe_.Reset();
    probe_pending_ = false;
  }

  void Close() {
    Release();
    device_ = nullptr;
    shared_ = nullptr;
    copies_ = false;
    refused_ = false;
    size_ = {};
  }

  // The copy of the render rect on `context`, its compute bindings left empty; returns what DLSS reads (as MotionXy's).
  ID3D11Texture2D* Record(ID3D11DeviceContext* context, UINT width, UINT height) {
    if (!copies_ || refused_) return shared_;
    if (internal::MotionFullCopy()) {
      width = MotionXy::WHOLE;
      height = MotionXy::WHOLE;
    }
    width = std::min(width, size_[0]);
    height = std::min(height, size_[1]);
    if (!xy_) {
      D3D11_TEXTURE2D_DESC desc = {};
      shared_->GetDesc(&desc);
      desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
      desc.MiscFlags = 0;
      const bool made = SUCCEEDED(device_->CreateComputeShader(MOTION_XY_11, sizeof(MOTION_XY_11), nullptr, shader_.GetAddressOf()))
                        && SUCCEEDED(device_->CreateShaderResourceView(shared_, nullptr, source_.GetAddressOf()));
      // As MotionXy's: R32G32_FLOAT, else R16G16_FLOAT (DLSS refuses the R32G32B32A32_FLOAT share: none would leave it off).
      const bool wide = desc.Format == DXGI_FORMAT_R32G32B32A32_FLOAT;
      for (const DXGI_FORMAT format : {(wide ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R16G16_FLOAT), DXGI_FORMAT_R16G16_FLOAT}) {
        desc.Format = format;
        if (!made
            || (SUCCEEDED(device_->CreateTexture2D(&desc, nullptr, xy_.ReleaseAndGetAddressOf()))
                && SUCCEEDED(device_->CreateUnorderedAccessView(xy_.Get(), nullptr, target_.ReleaseAndGetAddressOf())))) {
          break;
        }
        xy_.Reset();
      }
      if (!xy_) {
        Release();
        refused_ = true;
        reshade::log::message(reshade::log::level::warning,
                              (wide ? "[TW DLAA helper] The D3D11 motion copy could not be made: the shared R32G32B32A32_FLOAT goes as it is, "
                                      "which DLSS refuses (DLSS off until the next set)."
                                    : "[TW DLAA helper] The D3D11 motion copy could not be made."));
        return shared_;
      }
      reshade::log::message(reshade::log::level::info,
                            std::format("[TW DLAA helper] The D3D11 motion copy made: {} {} x {}.",
                                        (desc.Format == DXGI_FORMAT_R32G32_FLOAT ? "R32G32_FLOAT" : "R16G16_FLOAT"), desc.Width, desc.Height)
                                .c_str());
    }
    if (std::exchange(probe_pending_, false)) {
      std::array<uint32_t, 8> words = {};
      if (D3D11_MAPPED_SUBRESOURCE mapped = {}; SUCCEEDED(context->Map(probe_.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        std::memcpy(words.data(), mapped.pData, sizeof(words));
        context->Unmap(probe_.Get(), 0);
      }
      internal::LogProbe("D3D11", probe_size_, words);
    }
    context->CSSetShader(shader_.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 1, source_.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, target_.GetAddressOf(), nullptr);
    context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    ID3D11ShaderResourceView* const no_source = nullptr;
    ID3D11UnorderedAccessView* const no_target = nullptr;
    context->CSSetShaderResources(0, 1, &no_source);
    context->CSSetUnorderedAccessViews(0, 1, &no_target, nullptr);
    context->CSSetShader(nullptr, nullptr, 0);
    if (internal::MotionProbe()) {
      D3D11_TEXTURE2D_DESC made = {};
      xy_->GetDesc(&made);
      const D3D11_TEXTURE2D_DESC probe_desc = {.Width = 4, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32_FLOAT,
                                               .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING,
                                               .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      if (made.Format == DXGI_FORMAT_R32G32_FLOAT && (probe_ || SUCCEEDED(device_->CreateTexture2D(&probe_desc, nullptr, probe_.GetAddressOf())))) {
        const auto corners = internal::Corners(width, height);
        for (UINT corner = 0; corner < 4; ++corner) {
          const auto& [x, y] = corners[corner];
          const D3D11_BOX box = {.left = x, .top = y, .front = 0, .right = x + 1, .bottom = y + 1, .back = 1};
          context->CopySubresourceRegion(probe_.Get(), 0, corner, 0, 0, xy_.Get(), 0, &box);
        }
        probe_size_ = {width, height};
        probe_pending_ = true;
      }
    }
    return xy_.Get();
  }

 private:
  ID3D11Device* device_ = nullptr;     // the caller's (it holds it)
  ID3D11Texture2D* shared_ = nullptr;  // likewise
  bool copies_ = false;
  bool refused_ = false;
  std::array<UINT, 2> size_ = {};
  ComPtr<ID3D11ComputeShader> shader_;
  ComPtr<ID3D11Texture2D> xy_;
  ComPtr<ID3D11ShaderResourceView> source_;
  ComPtr<ID3D11UnorderedAccessView> target_;
  ComPtr<ID3D11Texture2D> probe_;  // MotionProbe's staging texture
  std::array<UINT, 2> probe_size_ = {};
  bool probe_pending_ = false;
};

}  // namespace twattila::dlaa_helper
