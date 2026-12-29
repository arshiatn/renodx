/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include <include/reshade.hpp>

#include "../dlaa_bridge.h"
#include "./rr_psr.hpp"
#include "rr_last_guides.h"  // dxc -Fh (build.ps1)

namespace twattila::dlaa_helper {

using Microsoft::WRL::ComPtr;

// The add-on's last pass over Ray Reconstruction's two colour guides (aa_rr_guides_last.cs_5_0.hlsl, built for this device too): RTX
// Remix's roughness factor over the shine one, then the battle fog in the picture over both, with the same opacity. Its owner has waited for the
// slot's GPU work before Record.
class RrLastGuides {
 public:
  struct Inputs {
    uint32_t parts = 0;  // dlaa_bridge.h RR_LAST_*; 0: the guides stay
    std::array<float, dlaa_bridge::RR_LAST_CAMERA> camera = {};
    ID3D12Resource* depth = nullptr;  // the mirrors' own, not what they show
    ID3D12Resource* sun = nullptr;    // the bridge's rt_sun, the fog's numbers in it; null: no fog
  };

  // The `width` x `height` rect of both guides on `list` (it sets its own heap, root signature and pipeline), every texture in COMMON before
  // and after; `slot` is the list's; `roughness`: the guide as Ray Reconstruction gets it, not changed.
  void Record(ID3D12Device* device, ID3D12GraphicsCommandList* list, size_t slot, UINT width, UINT height, const Inputs& inputs,
              ID3D12Resource* roughness, ID3D12Resource* diffuse_albedo, ID3D12Resource* specular_albedo) {
    if (inputs.parts == 0 || refused_) return;
    const std::array<ID3D12Resource*, 2> guides = {diffuse_albedo, specular_albedo};
    if (!pipeline_) {
      const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {.CS = {.pShaderBytecode = RR_LAST_GUIDES, .BytecodeLength = sizeof(RR_LAST_GUIDES)}};
      const D3D12_DESCRIPTOR_HEAP_DESC heap = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = SLOT_VIEWS * RrPsr::HEAP_SLOTS,
                                               .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
      refused_ = !internal::LoadsTyped(device, guides) || FAILED(device->CreateRootSignature(0, RR_LAST_GUIDES, sizeof(RR_LAST_GUIDES), IID_PPV_ARGS(root_.ReleaseAndGetAddressOf())))
                 || FAILED(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(heap_.ReleaseAndGetAddressOf())))
                 || FAILED(device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(pipeline_.ReleaseAndGetAddressOf())));
      reshade::log::message((refused_ ? reshade::log::level::warning : reshade::log::level::info),
                            (refused_ ? "[TW DLAA helper] Ray Reconstruction's last guide pass could not be made: no fog and no Shine Detail in its guides."
                                      : "[TW DLAA helper] Ray Reconstruction's guides get their last pass here, behind what the mirrors show."));
      if (refused_) return;
    }
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    const SIZE_T first = SIZE_T{slot} * SLOT_VIEWS * step;
    D3D12_CPU_DESCRIPTOR_HANDLE place = {.ptr = heap_->GetCPUDescriptorHandleForHeapStart().ptr + first};
    device->CreateShaderResourceView(inputs.depth, nullptr, place);
    place.ptr += step;
    // Without the fog a null view: its mark reads 0.
    ID3D12Resource* const sun = ((inputs.parts & dlaa_bridge::RR_LAST_FOG) != 0 ? inputs.sun : nullptr);
    constexpr D3D12_SHADER_RESOURCE_VIEW_DESC NUMBERS = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                         .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
    device->CreateShaderResourceView(sun, &NUMBERS, place);
    place.ptr += step;
    // Without RTX Remix's factor a null view: the pass asks its size.
    ID3D12Resource* const rough = ((inputs.parts & dlaa_bridge::RR_LAST_ROUGHNESS) != 0 ? roughness : nullptr);
    constexpr D3D12_SHADER_RESOURCE_VIEW_DESC ROUGHNESS = {.Format = DXGI_FORMAT_R8_UNORM, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                           .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
    device->CreateShaderResourceView(rough, &ROUGHNESS, place);
    place.ptr += step;
    for (ID3D12Resource* const guide : guides) {
      device->CreateUnorderedAccessView(guide, nullptr, nullptr, place);
      place.ptr += step;
    }
    std::array<D3D12_RESOURCE_BARRIER, SLOT_VIEWS> barriers = {
        internal::FromCommon(diffuse_albedo, D3D12_RESOURCE_STATE_UNORDERED_ACCESS), internal::FromCommon(specular_albedo, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
        internal::FromCommon(inputs.depth, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE)};
    size_t count = 3;
    for (ID3D12Resource* const read : {sun, rough}) {
      if (read != nullptr) {
        barriers[count++] = internal::FromCommon(read, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
      }
    }
    const std::span<D3D12_RESOURCE_BARRIER> used = std::span(barriers).first(count);
    list->ResourceBarrier(static_cast<UINT>(used.size()), used.data());
    ID3D12DescriptorHeap* heaps[] = {heap_.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root_.Get());
    list->SetPipelineState(pipeline_.Get());
    list->SetComputeRoot32BitConstants(0, static_cast<UINT>(inputs.camera.size()), inputs.camera.data(), 0);
    list->SetComputeRootDescriptorTable(1, {.ptr = heap_->GetGPUDescriptorHandleForHeapStart().ptr + first});
    list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    internal::BackToCommon(used);
    list->ResourceBarrier(static_cast<UINT>(used.size()), used.data());
  }

 private:
  static constexpr UINT SLOT_VIEWS = 5;

  bool refused_ = false;  // for this device's life
  ComPtr<ID3D12RootSignature> root_;
  ComPtr<ID3D12PipelineState> pipeline_;
  ComPtr<ID3D12DescriptorHeap> heap_;
};

// Ray Reconstruction's guides at their end: what the mirrors show in them (rr_psr.hlsl: RTXDI FullSample's and RTXPT's), then the fog over all, also
// in a frame that painted nothing [NV: dx12_forest_ray_tracing renderer.cpp:2466-2475, :2491-2495; fog_apply.comp.hlsl:22, :226-254]. The join of the
// two is OURS: the forest's guides hold the water alone (raytrace_beauty_gi.rgen.hlsl:1316-1319). The other way round rr_psr.hlsl takes the water's own
// shine out of a guide that the fog has dimmed already, and what a mirror shows has none. Each pass gives them back in COMMON: that orders the two.
// RTX Remix's factor between the two, by the roughness that the mirrors' pass left [NV: dxvk-remix a437ee8 prepare_ray_reconstruction.comp.slang:
// 246-281] [OURS OP-678: one factor by the pixel's one mixed roughness; RTX Remix lays one on each surface by its own and adds them (:281, :291)].
struct RrGuides {
  RrPsr mirrors;
  RrLastGuides last;

  // As RrPsr::Record.
  ID3D12Resource* Record(ID3D12Device* device, ID3D12GraphicsCommandList* list, size_t slot, uint32_t frame, UINT width, UINT height,
                         const RrPsr::Inputs& inputs, const RrLastGuides::Inputs& over) {
#if defined(CONTROL_FOG_FIRST) || defined(CONTROL_FOG_TWICE)
    last.Record(device, list, slot, width, height, over, inputs.roughness, inputs.diffuse_albedo, inputs.specular_albedo);  // tests only
#endif
    ID3D12Resource* const motion = mirrors.Record(device, list, slot, frame, width, height, inputs);
#if defined(CONTROL_FOG_NEEDS_PATHS)
    if (frame == RrPsr::NO_FRAME) return motion;  // tests only
#endif
#if !defined(CONTROL_FOG_FIRST)
    last.Record(device, list, slot, width, height, over, inputs.roughness, inputs.diffuse_albedo, inputs.specular_albedo);
#endif
    return motion;
  }
};

}  // namespace twattila::dlaa_helper
