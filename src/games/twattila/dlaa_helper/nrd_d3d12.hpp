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
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../nrd_settings.hpp"
#include "rt_nrd_pair.h"

namespace twattila::dlaa_helper {

#if __has_include("rt_recorder_build.h")
// Tests: a planted fault of SIGMA's wiring (RENODX_TW_TEST_SIGMA_FAULT=<name>), one build for them all.
inline bool SigmaFault(std::wstring_view name) {
  static const std::wstring planted = [] {
    std::array<wchar_t, 64> value = {};
    GetEnvironmentVariableW(L"RENODX_TW_TEST_SIGMA_FAULT", value.data(), static_cast<DWORD>(value.size()));
    return std::wstring(value.data());
  }();
  return planted == name;
}
#else
constexpr bool SigmaFault(std::wstring_view) { return false; }
#endif

}  // namespace twattila::dlaa_helper

#if defined(RENODX_NRD)
// One NRD denoiser on the helper's D3D12 device, through NRD's own API (its compute dispatches on the caller's list, no
// NRI, nothing at run time beyond the helper): its pipelines, its pools, its inputs and output as textures of its own at
// the shared textures' size, one root signature (NRD's recommended shape: a root CBV, its samplers, a table of its most
// SRVs then its most UAVs). The camera is the bridge's view-projection (the game's registers), taken apart here: the addon
// has no separate matrices when it asks for a trace. Motion: the caller's screen-space motion when it has this frame's,
// else none but the camera's (NRD reprojects by these matrices).
namespace twattila::dlaa_helper {

// A texture of NRD's denoisers and the state that the lists recorded so far leave it in: one state, however many denoisers hold it.
struct Nrd12Texture {
  enum class Use : uint8_t {
    ALONE,    // one denoiser's: its history, its light, its outputs
    WORKING,  // from NRD's transient pool
    INPUT,    // the view depth, the normal, the sun's penumbra and translucency
  };
  Microsoft::WRL::ComPtr<ID3D12Resource> resource;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
  Use use = Use::ALONE;
  std::array<uint32_t, 2> size = {};
};

// The textures that several denoisers hold together: their working textures [NV: NRD README.md:129 "Textures from the transient pool can be
// reused by the application right after denoising"] and one view depth, one normal, one penumbra and one translucency [NV: NRD-Sample
// NRDSample.cpp:466-467, :497-498; RTXPT Sample.cpp:3615 "Direct inputs to denoiser are reused between passes"]. For denoisers of one device whose lists run in the order they are recorded in, on one queue, and of which none writes
// between another's inputs and its finishing pass. Across instances and of every size [NV: dxvk-remix a437ee8 rtx_nrd_context.h:125-126 "share
// these between all NRD instances", rtx_nrd_context.cpp:335-393]. A texture goes with the last denoiser that holds it.
class NrdSharedTextures {
 public:
  // One of this use, format and size that `held`, the asking denoiser's own so far, does not name [NV: InstanceImpl.cpp:773-783]; null: none.
  std::shared_ptr<Nrd12Texture> Find(Nrd12Texture::Use use, DXGI_FORMAT format, const std::array<uint32_t, 2>& size,
                                     std::span<const std::shared_ptr<Nrd12Texture>> held) {
    std::erase_if(textures_, [](const std::weak_ptr<Nrd12Texture>& texture) { return texture.expired(); });
    for (const std::weak_ptr<Nrd12Texture>& kept : textures_) {
      std::shared_ptr<Nrd12Texture> texture = kept.lock();
      if (texture->use == use && texture->format == format && texture->size == size && std::ranges::find(held, texture) == held.end()) return texture;
    }
    return nullptr;
  }
  void Put(const std::shared_ptr<Nrd12Texture>& texture) { textures_.push_back(texture); }

 private:
  std::vector<std::weak_ptr<Nrd12Texture>> textures_;
};

class Nrd12 {
 public:
  template <typename T>
  using ComPtr = Microsoft::WRL::ComPtr<T>;

  ~Nrd12() {
    if (instance_ != nullptr) nrd::DestroyInstance(*instance_);
  }

  // One denoiser's root signature and pipelines with one `finish_code`, the same at every size.
  struct Programs {
    ComPtr<ID3D12RootSignature> root;
    std::vector<ComPtr<ID3D12PipelineState>> pipelines;
    ComPtr<ID3D12PipelineState> finish;
  };

  // `made`: the root signature and pipelines of `denoiser` with `finish_code`, no textures; needs no Nrd12, on any thread.
  // `on_threads` (count, make) calls make with every index below count, on threads of its own or here, and waits for them.
  // `error`: why not (`made` is then empty).
  static bool MakePrograms(ID3D12Device* device, nrd::Denoiser denoiser, const void* finish_code, size_t finish_bytes, const auto& on_threads,
                           Programs* made, std::string* error) {
    *made = {};
    const nrd::DenoiserDesc denoiser_desc = {.identifier = IDENTIFIER, .denoiser = denoiser};
    const nrd::InstanceCreationDesc creation = {.denoisers = &denoiser_desc, .denoisersNum = 1};
    nrd::Instance* instance = nullptr;
    if (nrd::CreateInstance(creation, instance) != nrd::Result::SUCCESS) {
      *error = "NRD: its instance failed";
      return false;
    }
    const std::unique_ptr<nrd::Instance, decltype([](nrd::Instance* kept) { nrd::DestroyInstance(*kept); })> instance_kept(instance);
    const nrd::InstanceDesc& desc = *nrd::GetInstanceDesc(*instance);
    std::array<D3D12_DESCRIPTOR_RANGE, 2> ranges = {{
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = desc.descriptorPoolDesc.perSetTexturesMaxNum, .BaseShaderRegister = desc.resourcesBaseRegisterIndex,
         .RegisterSpace = desc.resourcesSpaceIndex, .OffsetInDescriptorsFromTableStart = 0},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = desc.descriptorPoolDesc.perSetStorageTexturesMaxNum, .BaseShaderRegister = desc.resourcesBaseRegisterIndex,
         .RegisterSpace = desc.resourcesSpaceIndex, .OffsetInDescriptorsFromTableStart = desc.descriptorPoolDesc.perSetTexturesMaxNum},
    }};
    const std::array<D3D12_ROOT_PARAMETER, 2> parameters = {{
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV,
         .Descriptor = {.ShaderRegister = desc.constantBufferRegisterIndex, .RegisterSpace = desc.constantBufferAndSamplersSpaceIndex}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
         .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}},
    }};
    std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
    for (uint32_t index = 0; index < desc.samplersNum; ++index) {
      const bool linear = desc.samplers[index] == nrd::Sampler::LINEAR_CLAMP;
      samplers.push_back({
          .Filter = linear ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_MIN_MAG_MIP_POINT,
          .AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
          .AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
          .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
          .MaxLOD = D3D12_FLOAT32_MAX,
          .ShaderRegister = desc.samplersBaseRegisterIndex + index,
          .RegisterSpace = desc.constantBufferAndSamplersSpaceIndex,
      });
    }
    const D3D12_ROOT_SIGNATURE_DESC root_desc = {
        .NumParameters = static_cast<UINT>(parameters.size()),
        .pParameters = parameters.data(),
        .NumStaticSamplers = static_cast<UINT>(samplers.size()),
        .pStaticSamplers = samplers.data(),
    };
    ComPtr<ID3DBlob> serialized;
    if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, serialized.GetAddressOf(), nullptr))
        || FAILED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(made->root.GetAddressOf())))) {
      *error = "NRD: its root signature failed";
      return false;
    }
    made->pipelines.resize(desc.pipelinesNum);
    // NRD's own, then the finishing pass; each index writes its own state alone.
    on_threads(size_t{desc.pipelinesNum} + 1, [&](size_t index) {
      const bool finish = index == desc.pipelinesNum;
      const D3D12_SHADER_BYTECODE code = (finish ? D3D12_SHADER_BYTECODE{finish_code, finish_bytes}
                                                 : D3D12_SHADER_BYTECODE{desc.pipelines[index].computeShaderDXIL.bytecode, desc.pipelines[index].computeShaderDXIL.size});
      const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = made->root.Get(), .CS = code};
      ComPtr<ID3D12PipelineState>& state = (finish ? made->finish : made->pipelines[index]);
      if (code.pShaderBytecode != nullptr) {
        device->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(state.GetAddressOf()));
      }
    });
    if (const auto failed = std::ranges::find_if(made->pipelines, [](const auto& pipeline) { return pipeline == nullptr; }); failed != made->pipelines.end()) {
      *error = "NRD: pipeline " + std::string(desc.pipelines[failed - made->pipelines.begin()].shaderIdentifier) + " failed";
      *made = {};
      return false;
    }
    if (!made->finish) {
      *error = "NRD: the finishing pass's pipeline failed";
      *made = {};
      return false;
    }
    return true;
  }

  // The denoiser, its pools and pipelines at `width` x `height`, for `slots` requests at once; `finish_code`: a compute
  // shader of the caller's on this root signature (t and u registers from 0; FinishSh's constants b0, space1). `error`: why not.
  // `kept`: this denoiser's programs where it was made before on this device (empty: made here, and put there). `shared`: what it holds together
  // with the other denoisers (null: nothing); it outlives this object.
  bool Create(ID3D12Device* device, nrd::Denoiser denoiser, UINT slots, uint32_t width, uint32_t height, const void* finish_code, size_t finish_bytes,
              std::string* error, Programs* kept = nullptr, NrdSharedTextures* shared = nullptr) {
    device_ = device;
    shared_ = shared;
    slots_ = slots;
    width_ = width;
    height_ = height;
    const nrd::DenoiserDesc denoiser_desc = {.identifier = IDENTIFIER, .denoiser = denoiser};
    const nrd::InstanceCreationDesc creation = {.denoisers = &denoiser_desc, .denoisersNum = 1};
    if (nrd::CreateInstance(creation, instance_) != nrd::Result::SUCCESS) {
      *error = "NRD: its instance failed";
      return false;
    }
    const nrd::InstanceDesc& desc = *nrd::GetInstanceDesc(*instance_);
    srv_count_ = desc.descriptorPoolDesc.perSetTexturesMaxNum;
    uav_count_ = desc.descriptorPoolDesc.perSetStorageTexturesMaxNum;
    constants_size_ = (desc.constantBufferMaxDataSize + 255u) & ~255u;
    Programs own;
    if (kept == nullptr) {
      kept = &own;
    }
    const auto here = [](size_t count, const auto& make) {
      for (size_t index = 0; index < count; ++index) make(index);
    };
    if (!kept->finish && !MakePrograms(device_, denoiser, finish_code, finish_bytes, here, kept, error)) return false;
    root_ = kept->root;
    pipelines_ = kept->pipelines;
    finish_ = kept->finish;
    const auto pool = [&](const nrd::TextureDesc* textures, uint32_t count, Nrd12Texture::Use use, std::vector<std::shared_ptr<Nrd12Texture>>* made) {
      for (uint32_t index = 0; index < count; ++index) {
        std::shared_ptr<Nrd12Texture> texture = Make(NRD_FORMATS[static_cast<size_t>(textures[index].format)], textures[index].downsampleFactor, use);
        if (!texture) return false;
        made->push_back(std::move(texture));
      }
      return true;
    };
    if (!pool(desc.permanentPool, desc.permanentPoolSize, Nrd12Texture::Use::ALONE, &permanent_)
        || !pool(desc.transientPool, desc.transientPoolSize, Nrd12Texture::Use::WORKING, &transient_)) {
      *error = "NRD: its textures failed (no memory)";
      return false;
    }
    if (denoiser == nrd::Denoiser::SIGMA_SHADOW_TRANSLUCENCY) {
      const std::span<const nrd::PipelineDesc> pipelines(desc.pipelines, desc.pipelinesNum);
      clear_ = static_cast<uint32_t>(std::ranges::find(pipelines, std::string_view("Clear.cs.hlsl|FLOAT=1"), [](const nrd::PipelineDesc& pipeline) { return std::string_view(pipeline.shaderIdentifier); })
                                     - pipelines.begin());
      if (clear_ == desc.pipelinesNum || transient_.size() <= SIGMA_DATA_2
          || transient_[SIGMA_DATA_2]->format != DXGI_FORMAT_R16_FLOAT) {
        *error = "NRD: SIGMA's passes are not NRD 8f54396's";
        return false;
      }
    }
    const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = slots_ * MAX_TABLES * (srv_count_ + uav_count_),
                                                  .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    const D3D12_HEAP_PROPERTIES upload = {.Type = D3D12_HEAP_TYPE_UPLOAD};
    const D3D12_RESOURCE_DESC constants_desc = {
        .Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
        .Width = uint64_t{slots_} * MAX_TABLES * constants_size_,
        .Height = 1,
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        .SampleDesc = {.Count = 1},
        .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
    };
    if (FAILED(device_->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(heap_.GetAddressOf())))
        || FAILED(device_->CreateCommittedResource(&upload, D3D12_HEAP_FLAG_NONE, &constants_desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                   IID_PPV_ARGS(constants_.GetAddressOf())))
        || FAILED(constants_->Map(0, nullptr, reinterpret_cast<void**>(&constants_data_)))) {
      *error = "NRD: its descriptors or constants failed";
      return false;
    }
    descriptor_size_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    return true;
  }

  // An input or output of the denoiser's, a texture of this object's: the size over `downsample`. `shared`: the one that every denoiser of
  // this size names which asks so. In place of the one added before, for which the card is done with every list. Null: no memory, that one stays.
  ID3D12Resource* Add(nrd::ResourceType type, DXGI_FORMAT format, uint32_t downsample = 1, bool shared = false) {
    std::shared_ptr<Nrd12Texture> texture = Make(format, downsample, shared ? Nrd12Texture::Use::INPUT : Nrd12Texture::Use::ALONE);
    if (!texture) return nullptr;
    return (own_[type] = std::move(texture))->resource.Get();
  }

  // An `Add`ed one (null: none of that type).
  [[nodiscard]] ID3D12Resource* Added(nrd::ResourceType type) const {
    const auto found = own_.find(type);
    return (found != own_.end() ? found->second->resource.Get() : nullptr);
  }
  [[nodiscard]] D3D12_RESOURCE_STATES StateOf(nrd::ResourceType type) const { return own_.at(type)->state; }
  // Whether the `Add`ed one was asked for as `shared`.
  [[nodiscard]] bool Shares(nrd::ResourceType type) const { return own_.at(type)->use == Nrd12Texture::Use::INPUT; }

  // This frame's dispatches on `list`, once a frame with a history (they take its descriptor heap and root signature: the caller sets
  // its own again). `view_projection`: the camera's registers (clip = dot(position, row)) for places from `eye` (0: from the
  // map's origin); `drawn_jitter`: how far the picture
  // was drawn beside it, over the rect, x right, y down (0: not at all, or its rows hold it); `settings`: the denoiser's.
  // `Add`ed inputs hold this frame's data, in UAV or SRV state as this object last left them (all textures start as
  // UAVs). `screen_motion`: the caller's IN_MV in place of the `Add`ed one (RG16F, RG32F or RGBA32F with xy [NV: NRDDescs.h
  // IN_MV "RG16f+"], viewed in its own format; the rect's pixels to where each pixel
  // was last frame, without the jitter; in NON_PIXEL_SHADER_RESOURCE through Run); null: none but the camera's. NRD reads
  // its z too (float3, times motionVectorScale.z = 0 here): an RGBA32F one's z must stay finite (the add-on's typed store
  // fills it with a copy of x / y, which aa_dlaa_prepare keeps finite).
  // `confidence`: how much of the history holds, the matte light's and the shine's (IN_DIFF_CONFIDENCE, IN_SPEC_CONFIDENCE; the caller's,
  // R8_UNORM, of any size, over the last frame's picture [NV: NRDDescs.h:54-55]; in NON_PIXEL_SHADER_RESOURCE through Run); null: none.
  // `restart`: this frame resets every denoiser's history (NRD-Sample's global reset, CLEAR_AND_RESTART [NV:
  // main :3481]). A new rect size continues it: NRD reprojects from rectSizePrev [NV: main :3472-3473, :3481].
  bool Run(ID3D12GraphicsCommandList* list, UINT slot, const std::array<float, 16>& view_projection, const std::array<float, 4>& eye,
           const std::array<float, 2>& drawn_jitter, uint32_t frame,
           bool restart, uint32_t width, uint32_t height, float units_per_metre, const void* settings, ID3D12Resource* screen_motion,
           const std::array<ID3D12Resource*, 2>& confidence = {}) {
    const bool first = runs_ == 0;
    nrd::CommonSettings common = {};
    NrdView view = {};
    if (!NrdCamera(view_projection, eye, drawn_jitter, width, height, first ? nullptr : &last_view_, &view, &common)) return false;
    // The one that brings the history back restarts: the output holds another light's shadow by then, which SIGMA's copy takes as last frame's.
    // The Denoiser row's switch asks for it too (rt_d3d12.hpp AoDenoisingOf), so the planted fault leaves both out.
    const uint32_t frames_since_reset = (keeps_history ? FramesSinceReset(frame, (restart || !kept_history_) && !SigmaFault(L"no_restart")) : 0u);
    const bool screen_space = screen_motion != nullptr;
    NrdCommon({.textures = {width_, height_},
               .rect = {width, height},
               .last_rect = {first ? width : last_width_, first ? height : last_height_},
               .units_per_metre = units_per_metre,
               .screen_motion = screen_space,
               .index = frame,  // one number for every denoiser of a frame [NV: main :3480; RTXPT Sample.cpp:3625] (R-2917)
               .since_reset = frames_since_reset,
               .denoising_range = denoising_range,
               .fixed_ms = fixed_frame_ms},
              &common);
    if (!keeps_history) {
      common.accumulationMode = nrd::AccumulationMode::CONTINUE;  // NRD's own first use clears all the same [NV: InstanceImpl.cpp:258-259]
    }
#if __has_include("rt_recorder_build.h")
    if (passthrough) common.splitScreen = 1.f;
#endif
    const bool confident = confidence[0] != nullptr && confidence[1] != nullptr;
    common.isHistoryConfidenceAvailable = confident;
    if (nrd::SetCommonSettings(*instance_, common) != nrd::Result::SUCCESS || nrd::SetDenoiserSettings(*instance_, IDENTIFIER, settings) != nrd::Result::SUCCESS) return false;
    const nrd::DispatchDesc* dispatches = nullptr;
    uint32_t dispatch_count = 0;
    const nrd::Identifier identifier = IDENTIFIER;
#if defined(CONTROL_NRD_TWICE)
    const UINT first_table = second_call_ ? next_table_ : 0u;
#else
    const UINT first_table = 0u;
#endif
    if (nrd::GetComputeDispatches(*instance_, &identifier, 1, dispatches, dispatch_count) != nrd::Result::SUCCESS
        || first_table + dispatch_count + 2 > MAX_TABLES) {
      return false;
    }
    ++runs_;
    frames_since_reset_ = frames_since_reset;
    kept_history_ = keeps_history;
    last_frame_ = frame;
    last_width_ = width;
    last_height_ = height;
    last_view_ = view;
    next_table_ = first_table;
    slot_ = slot;
    ID3D12DescriptorHeap* heaps[] = {heap_.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root_.Get());
    const nrd::InstanceDesc& desc = *nrd::GetInstanceDesc(*instance_);
    D3D12_GPU_VIRTUAL_ADDRESS constants_address = constants_->GetGPUVirtualAddress();
    Nrd12Texture screen_motion_texture = {.resource = screen_motion, .format = (screen_space ? screen_motion->GetDesc().Format : DXGI_FORMAT_UNKNOWN),
                                          .state = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
    std::array<Nrd12Texture, 2> confidence_textures;
    for (size_t lobe = 0; lobe < confidence.size(); ++lobe) {
      confidence_textures[lobe] = {.resource = confidence[lobe], .format = DXGI_FORMAT_R8_UNORM, .state = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
    }
    // SIGMA's last pass takes a pixel's neighbours, 2 away, without a look at their depth: beside a pixel out of range, which no pass writes, it
    // reads what its second penumbra held there (SIGMA_TemporalStabilization.cs.hlsl:94-116). 0, as after NRD's own clear, is a surface turned
    // away and has no weight. [OURS OP-556: every frame, where NVIDIA clears at a restart alone: else an older frame's or another denoiser's shows.
    // Measured against 128 rays a pixel where the two differ, the sun = 1: the squared error of water's edges .062 +- .013 less, of masts
    // against the sky .134 +- .006 less while nobody shares these textures.] The history's copy is NVIDIA's, without the tiles that are all sky
    // now: a whole one was no nearer there (SIGMA_Copy.cs.hlsl:27-30; .063 +- .004 farther with the reflections' REBLUR beside it, equal without).
    const bool stabilizes = keeps_history && clear_ != UINT32_MAX;
#if __has_include("rt_recorder_build.h")
    if (whole_history && stabilizes) {
      const std::array<std::pair<Nrd12Texture*, Nrd12Texture*>, 2> copies = {{{Own(nrd::ResourceType::OUT_SHADOW_TRANSLUCENCY), transient_[SIGMA_HISTORY].get()},
                                                                             {permanent_[0].get(), transient_[SIGMA_HISTORY + 1].get()}}};
      for (const auto& [from, to] : copies) {
        const std::array<D3D12_RESOURCE_BARRIER, 2> barriers = {Transitioned(from, D3D12_RESOURCE_STATE_COPY_SOURCE), Transitioned(to, D3D12_RESOURCE_STATE_COPY_DEST)};
        list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
        list->CopyResource(to->resource.Get(), from->resource.Get());
      }
    }
#endif
    if (stabilizes) {
      const UINT table = TableStart();
      std::vector<D3D12_RESOURCE_BARRIER> barriers;
      Written(transient_[SIGMA_DATA_2].get(), table, 0, &barriers);
      list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
      struct {  // [NV: Clear.resources.hlsli ClearConstants]
        std::array<int32_t, 2> size;
        std::array<int32_t, 2> origin;
        std::array<float, 3> unread;
      } whole = {.size = {static_cast<int32_t>(width_), static_cast<int32_t>(height_)}};
      const uint64_t offset = uint64_t{table / (srv_count_ + uav_count_)} * constants_size_;
      std::memcpy(constants_data_ + offset, &whole, sizeof(whole));
      list->SetComputeRootConstantBufferView(0, constants_address + offset);
      list->SetComputeRootDescriptorTable(1, Gpu(table));
      list->SetPipelineState(pipelines_[clear_].Get());
      list->Dispatch((width_ + 15) / 16, (height_ + 15) / 16, 1);
    }
    for (uint32_t index = 0; index < dispatch_count; ++index) {
      const nrd::DispatchDesc& dispatch = dispatches[index];
      const nrd::PipelineDesc& pipeline = desc.pipelines[dispatch.pipelineIndex];
      const UINT table = TableStart();
      std::vector<D3D12_RESOURCE_BARRIER> barriers;
      uint32_t resource = 0;
      UINT srv = 0;
      UINT uav = 0;
      for (uint32_t range = 0; range < pipeline.resourceRangesNum; ++range) {
        for (uint32_t count = 0; count < pipeline.resourceRanges[range].descriptorsNum; ++count) {
          const nrd::ResourceDesc& item = dispatch.resources[resource++];
          const bool read = item.descriptorType == nrd::DescriptorType::TEXTURE;
          Nrd12Texture* const texture = (item.type == nrd::ResourceType::PERMANENT_POOL)                    ? permanent_[item.indexInPool].get()
                                        : (item.type == nrd::ResourceType::TRANSIENT_POOL)                  ? transient_[item.indexInPool].get()
                                        : (item.type == nrd::ResourceType::IN_MV && screen_space)           ? &screen_motion_texture
                                        : (item.type == nrd::ResourceType::IN_DIFF_CONFIDENCE && confident) ? &confidence_textures[0]
                                        : (item.type == nrd::ResourceType::IN_SPEC_CONFIDENCE && confident) ? &confidence_textures[1]
                                                                                                            : Own(item.type);
          if (read) {
            Shown(texture, table, srv++, &barriers);
          } else {
            Written(texture, table, uav++, &barriers);
          }
        }
      }
      if (!barriers.empty()) list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
      if (!dispatch.constantBufferDataMatchesPreviousDispatch && dispatch.constantBufferDataSize != 0) {
        // Each table's own constants (the slot's tables in order).
        const uint64_t offset = uint64_t{table / (srv_count_ + uav_count_)} * constants_size_;
        std::memcpy(constants_data_ + offset, dispatch.constantBufferData, dispatch.constantBufferDataSize);
        constants_address = constants_->GetGPUVirtualAddress() + offset;
      }
      list->SetComputeRootConstantBufferView(0, constants_address);
      list->SetComputeRootDescriptorTable(1, Gpu(table));
      list->SetPipelineState(pipelines_[dispatch.pipelineIndex].Get());
      list->Dispatch(dispatch.gridWidth, dispatch.gridHeight, 1);
    }
    // REBLUR's last pass binds the motion as an output: back to the state the caller hands it over in.
    if (screen_space && screen_motion_texture.state != D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE) {
      const D3D12_RESOURCE_BARRIER back = Transitioned(&screen_motion_texture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
      list->ResourceBarrier(1, &back);
    }
#if defined(CONTROL_NRD_TWICE)
    // CONTROL (tests only, hn_proof.ps1): every request calls again for its frame, as a second request in one frame
    // would (its tables and constants after these, on the same list).
    if (!second_call_) {
      second_call_ = true;
      const bool again = Run(list, slot, view_projection, eye, drawn_jitter, frame, restart, width, height, units_per_metre, settings, screen_motion, confidence);
      second_call_ = false;
      return again;
    }
#endif
    return true;
  }

  // NrdFramesSinceReset, for the settings of the Run of `frame`.
  uint32_t FramesSinceReset(uint32_t frame, bool restart) const {
    return NrdFramesSinceReset({.frames = runs_, .since_reset = frames_since_reset_, .last_frame = last_frame_}, frame, restart);
  }

  // NrdFps by `clock` or the fixed frame time.
  float Fps(const NrdFrameClock& clock) const { return NrdFps((fixed_frame_ms > 0.f) ? fixed_frame_ms : clock.SmoothedMs()); }

  // The caller's finishing pass after Run, on its root signature: t0 this object's `output`, t1 the caller's `shown` as
  // the format `shown_view` says (in a state it can be read in; null: this object's IN_VIEWZ), u0 the caller's `written`
  // (a UAV now), over the rect. `second`: u1, a UAV too (null: a null view). `light_packed`: rt_nrd_finish.hlsl's.
  void Finish(ID3D12GraphicsCommandList* list, nrd::ResourceType output, ID3D12Resource* shown, const D3D12_SHADER_RESOURCE_VIEW_DESC& shown_view, ID3D12Resource* written, DXGI_FORMAT written_format,
              ID3D12Resource* second = nullptr, DXGI_FORMAT second_format = DXGI_FORMAT_R8G8B8A8_UNORM, uint32_t light_packed = 0) {
    const UINT table = TableStart();
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    Shown(Own(output), table, 0, &barriers);
    if (shown != nullptr) {
      device_->CreateShaderResourceView(shown, &shown_view, Cpu(table + 1));
    } else {
      Shown(Own(nrd::ResourceType::IN_VIEWZ), table, 1, &barriers);
    }
    if (!barriers.empty()) list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    const D3D12_UNORDERED_ACCESS_VIEW_DESC written_view = {.Format = written_format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
    device_->CreateUnorderedAccessView(written, nullptr, &written_view, Cpu(table + srv_count_));
    if (uav_count_ > 1) {
      const D3D12_UNORDERED_ACCESS_VIEW_DESC second_view = {.Format = second_format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
      device_->CreateUnorderedAccessView(second, nullptr, &second_view, Cpu(table + srv_count_ + 1));
    }
    const uint64_t offset = uint64_t{table / (srv_count_ + uav_count_)} * constants_size_;
    std::memcpy(constants_data_ + offset, &light_packed, sizeof(light_packed));
    list->SetComputeRootConstantBufferView(0, constants_->GetGPUVirtualAddress() + offset);
    list->SetComputeRootDescriptorTable(1, Gpu(table));
    list->SetPipelineState(finish_.Get());
    list->Dispatch((last_width_ + 7) / 8, (last_height_ + 7) / 8, 1);
    const D3D12_RESOURCE_BARRIER uav_barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
    list->ResourceBarrier(1, &uav_barrier);
  }

  // Finish where this frame's Run refused a checkerboard's light (R16G16B16A16_FLOAT, width x height): this object's packed input, stretched
  // over the picture. The next Run misses this frame, so it restarts, whatever the last rect was.
  void FinishRefused(ID3D12GraphicsCommandList* list, UINT slot, ID3D12Resource* positions, const D3D12_SHADER_RESOURCE_VIEW_DESC& positions_view, ID3D12Resource* written,
                     uint32_t width, uint32_t height) {
    BindWithoutRun(list, slot);
    last_width_ = width;
    last_height_ = height;
    Finish(list, nrd::ResourceType::IN_DIFF_RADIANCE_HITDIST, positions, positions_view, written, DXGI_FORMAT_R16G16B16A16_FLOAT, nullptr, DXGI_FORMAT_R8G8B8A8_UNORM, 2);
  }

  // The finishing pass of REBLUR_DIFFUSE_SH (rt_nrd_finish_sh.hlsl), at `width` x `height` render pixels, `scale` of them a
  // denoised texel each way: t0 / t2 this object's SH outputs, t1 `positions` (as `positions_view` says) and t3 `normals`,
  // both readable now, t4 this object's IN_VIEWZ, u0 `written` (R16G16B16A16_FLOAT, a UAV now). By the last Run's camera.
  void FinishSh(ID3D12GraphicsCommandList* list, ID3D12Resource* positions, const D3D12_SHADER_RESOURCE_VIEW_DESC& positions_view, ID3D12Resource* normals,
                ID3D12Resource* written, uint32_t width, uint32_t height, uint32_t scale) {
    const UINT table = TableStart();
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    Shown(Own(nrd::ResourceType::OUT_DIFF_SH0), table, 0, &barriers);
    device_->CreateShaderResourceView(positions, &positions_view, Cpu(table + 1));
    Shown(Own(nrd::ResourceType::OUT_DIFF_SH1), table, 2, &barriers);
    device_->CreateShaderResourceView(normals, nullptr, Cpu(table + 3));
    Shown(Own(nrd::ResourceType::IN_VIEWZ), table, 4, &barriers);
    if (!barriers.empty()) list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    const D3D12_UNORDERED_ACCESS_VIEW_DESC written_view = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
    device_->CreateUnorderedAccessView(written, nullptr, &written_view, Cpu(table + srv_count_));
    struct {  // rt_nrd_finish_sh.hlsl Resolve
      std::array<float, 4> depth_row;
      std::array<float, 3> camera;
      uint32_t scale;
      std::array<uint32_t, 2> grid;
      std::array<uint32_t, 2> pixels;
    } resolve = {.camera = LastCamera(), .scale = scale, .grid = {last_width_, last_height_}, .pixels = {width, height}};
    const std::array<float, 16>& view = last_view_.world_to_view;
    resolve.depth_row = {view[2], view[6], view[10], view[14]};
    const uint64_t offset = uint64_t{table / (srv_count_ + uav_count_)} * constants_size_;
    std::memcpy(constants_data_ + offset, &resolve, sizeof(resolve));
    list->SetComputeRootConstantBufferView(0, constants_->GetGPUVirtualAddress() + offset);
    list->SetComputeRootDescriptorTable(1, Gpu(table));
    list->SetPipelineState(finish_.Get());
    list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    const D3D12_RESOURCE_BARRIER uav_barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
    list->ResourceBarrier(1, &uav_barrier);
  }

  // The finishing pass of the reflections (rt_nrd_finish.hlsl NRD_FINISH_REFLECT): t0 this object's output, t1 its IN_VIEWZ, u0
  // `written` (R16G16B16A16_FLOAT, a UAV now), over the last rect. For the light that holds its material, all readable now: t2 `positions`
  // (as `positions_view` says), t3 `normals`, t4 `roughness` (as the front read them), t5 `specular_f0` (null without one).
  // `lobe`: the shader's. By the last Run's camera, as FinishSh.
  void FinishReflection(ID3D12GraphicsCommandList* list, ID3D12Resource* positions, const D3D12_SHADER_RESOURCE_VIEW_DESC& positions_view, ID3D12Resource* normals,
                        ID3D12Resource* roughness, ID3D12Resource* specular_f0, ID3D12Resource* written, uint32_t lobe) {
    assert(srv_count_ >= 6);
    const UINT table = TableStart();
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    Shown(Own(nrd::ResourceType::OUT_SPEC_RADIANCE_HITDIST), table, 0, &barriers);
    Shown(Own(nrd::ResourceType::IN_VIEWZ), table, 1, &barriers);
    if (!barriers.empty()) list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    device_->CreateShaderResourceView(positions, &positions_view, Cpu(table + 2));
    device_->CreateShaderResourceView(normals, nullptr, Cpu(table + 3));
    D3D12_SHADER_RESOURCE_VIEW_DESC f0_view = {.Format = DXGI_FORMAT_R8G8B8A8_UNORM, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                     .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
    device_->CreateShaderResourceView(specular_f0, &f0_view, Cpu(table + 5));
    f0_view.Format = DXGI_FORMAT_R8_UNORM;
    device_->CreateShaderResourceView(roughness, &f0_view, Cpu(table + 4));
    const D3D12_UNORDERED_ACCESS_VIEW_DESC written_view = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
    device_->CreateUnorderedAccessView(written, nullptr, &written_view, Cpu(table + srv_count_));
    struct {  // rt_nrd_finish.hlsl Finish
      std::array<float, 3> camera;
      uint32_t lobe;
    } finish = {.camera = LastCamera(), .lobe = lobe};
    const uint64_t offset = uint64_t{table / (srv_count_ + uav_count_)} * constants_size_;
    std::memcpy(constants_data_ + offset, &finish, sizeof(finish));
    list->SetComputeRootConstantBufferView(0, constants_->GetGPUVirtualAddress() + offset);
    list->SetComputeRootDescriptorTable(1, Gpu(table));
    list->SetPipelineState(finish_.Get());
    list->Dispatch((last_width_ + 7) / 8, (last_height_ + 7) / 8, 1);
    const D3D12_RESOURCE_BARRIER uav_barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
    list->ResourceBarrier(1, &uav_barrier);
  }

  // The finishing pass of the pair (rt_nrd_finish.hlsl NRD_FINISH_PAIR; REBLUR_DIFFUSE_SPECULAR), width x height: t0 / t1 this
  // object's two outputs (`denoised` off, or a Run that refused: its packed inputs), t2 its IN_VIEWZ, t3 `light_surface`
  // (RGBA32_UINT) and t4 `positions` (as `positions_view` says), both readable now; u0 `bounce` (R16G16B16A16_FLOAT) and u1
  // `light` (as `light_format`), UAVs now; null for what `flags` leave out. `ran`: this frame's Run on `list` returned true. `flags`:
  // rt_nrd_pair.h PAIR_*. `strength`: read with PAIR_PATHS alone, above 0 then (at 0 no light gets through the bounce: the
  // caller leaves PAIR_PATHS out and the torches come finished in `light`).
  void FinishPair(ID3D12GraphicsCommandList* list, UINT slot, bool ran, bool denoised, ID3D12Resource* light_surface, ID3D12Resource* positions,
                  const D3D12_SHADER_RESOURCE_VIEW_DESC& positions_view, ID3D12Resource* bounce, ID3D12Resource* light, DXGI_FORMAT light_format,
                  uint32_t width, uint32_t height, float strength, uint32_t flags) {
    assert(srv_count_ >= 5 && uav_count_ >= 2 && ((flags & PAIR_PATHS) == 0 || strength > 0.f));
    if (!ran) BindWithoutRun(list, slot);
    const UINT table = TableStart();
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    Shown(Own((ran && denoised) ? nrd::ResourceType::OUT_DIFF_RADIANCE_HITDIST : nrd::ResourceType::IN_DIFF_RADIANCE_HITDIST), table, 0, &barriers);
    Shown(Own((ran && denoised) ? nrd::ResourceType::OUT_SPEC_RADIANCE_HITDIST : nrd::ResourceType::IN_SPEC_RADIANCE_HITDIST), table, 1, &barriers);
    Shown(Own(nrd::ResourceType::IN_VIEWZ), table, 2, &barriers);
    const D3D12_SHADER_RESOURCE_VIEW_DESC surface_view = {.Format = DXGI_FORMAT_R32G32B32A32_UINT,
                                                          .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                          .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                          .Texture2D = {.MipLevels = 1}};
    device_->CreateShaderResourceView(light_surface, &surface_view, Cpu(table + 3));
    device_->CreateShaderResourceView(positions, &positions_view, Cpu(table + 4));
    if (!barriers.empty()) list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    const D3D12_UNORDERED_ACCESS_VIEW_DESC bounce_view = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
    device_->CreateUnorderedAccessView(bounce, nullptr, &bounce_view, Cpu(table + srv_count_));
    const D3D12_UNORDERED_ACCESS_VIEW_DESC light_view = {.Format = light_format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
    device_->CreateUnorderedAccessView(light, nullptr, &light_view, Cpu(table + srv_count_ + 1));
    const struct {  // rt_nrd_finish.hlsl Pair
      std::array<uint32_t, 2> size;
      float one_over_strength;
      uint32_t flags;
    } pair = {.size = {width, height}, .one_over_strength = (strength > 0.f) ? 1.f / strength : 0.f, .flags = flags};
    const uint64_t offset = uint64_t{table / (srv_count_ + uav_count_)} * constants_size_;
    std::memcpy(constants_data_ + offset, &pair, sizeof(pair));
    list->SetComputeRootConstantBufferView(0, constants_->GetGPUVirtualAddress() + offset);
    list->SetComputeRootDescriptorTable(1, Gpu(table));
    list->SetPipelineState(finish_.Get());
    list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    const D3D12_RESOURCE_BARRIER uav_barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
    list->ResourceBarrier(1, &uav_barrier);
  }

  // The inputs (and output: its contents stay) back to UAVs for the caller's passes before the next Run.
  void ToWritten(ID3D12GraphicsCommandList* list) {
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    for (const auto& [type, texture] : own_) {
      if (texture->state != D3D12_RESOURCE_STATE_UNORDERED_ACCESS) barriers.push_back(Transitioned(texture.get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS));
    }
    if (!barriers.empty()) list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
  }

  // The memory of the textures that no other denoiser holds, what comes back when this one goes. `with_others`: of those that others hold too.
  uint64_t Bytes(bool with_others = false) const {
    uint64_t bytes = 0;
    const auto add = [&](const std::shared_ptr<Nrd12Texture>& texture) {
      if (!texture->resource || (texture.use_count() > 1) != with_others) return;
      const D3D12_RESOURCE_DESC desc = texture->resource->GetDesc();
      bytes += device_->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
    };
    std::ranges::for_each(permanent_, add);
    std::ranges::for_each(transient_, add);
    for (const auto& [type, texture] : own_) add(texture);
    return bytes;
  }

  // NRD's frame time in ms; 0 = NRD's own clock, which no other run repeats. REBLUR reads it, SIGMA and the occlusion
  // denoiser do not. Set by RENODX_TW_TEST_LOCKSTEP, the recorder, and R-1931's lab switch in the lab and hash builds
  // (rt_d3d12.hpp EnsureNrd, RENODX_TW_NRD_FIXED_FRAME_TIME).
  static constexpr float STEADY_FRAME_MS = 16.66f;
  float fixed_frame_ms = 0.f;
  // NrdFrame's.
  float denoising_range = NRD_DENOISING_RANGE;
  // Off: its settings keep no history (SigmaSettings::maxStabilizedFrameNum 0), so nothing is cleared, and it may Run once for each light of
  // a frame, each in slots of its own [NV: NRD README.md:950-952].
  bool keeps_history = true;

#if __has_include("rt_recorder_build.h")
  // RENODX_TW_PLAY_NRD_PASSTHROUGH (tests): NRD gives its input back [NV: Reblur.cpp "SPLIT_SCREEN (passthrough)"; NRD-Sample
  // NRDSample.cpp:3478 runs it so for its reference]: what our passes before and after it do to the light, without its filter.
  bool passthrough = false;
  // RENODX_TW_TEST_NRD_WHOLE_HISTORY (tests): SIGMA's history is copied whole before its passes. NVIDIA's copy leaves out the tiles that are all sky
  // now, and her last pass's filter reads some of them (SIGMA_TemporalStabilization.cs.hlsl:176-182): what stood there is the one thing that
  // denoisers with textures of their own and those that share them do not have in common.
  bool whole_history = false;

  // The recorder's (rt_d3d12.hpp): the history (the permanent pool's textures, resting in their states), the last frame's
  // fields; a play-back's denoiser takes them again with NRD's first use spent (a first use clears the history).
  static constexpr uint32_t LIBRARY = 0x8f54396;  // the NRD whose history it is, its commit
  struct Kept {
    uint32_t frame_index = 0;
    uint32_t last_frame = 0;
    uint32_t last_width = 0;
    uint32_t last_height = 0;
    std::array<float, 16> last_view_to_clip = {};
    std::array<float, 16> last_world_to_view = {};
    std::array<float, 2> last_jitter = {};
    std::array<float, 4> last_eye = {};
    uint32_t library = LIBRARY;
  };
  std::vector<std::pair<ID3D12Resource*, D3D12_RESOURCE_STATES>> History() const {
    std::vector<std::pair<ID3D12Resource*, D3D12_RESOURCE_STATES>> history;
    for (const std::shared_ptr<Nrd12Texture>& texture : permanent_) history.emplace_back(texture->resource.Get(), texture->state);
    return history;
  }
  Kept Saved() const {
    return {.frame_index = (kept_history_ ? runs_ : 0u), .last_frame = last_frame_, .last_width = last_width_, .last_height = last_height_,
            .last_view_to_clip = last_view_.view_to_clip, .last_world_to_view = last_view_.world_to_view, .last_jitter = last_view_.jitter, .last_eye = last_view_.eye};
  }
  void Restore(const Kept& kept) {
    runs_ = kept.frame_index;
    // At most this many frames since its last reset: its frames after the first (a recording's fields hold no more; they
    // stay as they are so that the older recordings still fit).
    frames_since_reset_ = std::max(kept.frame_index, 1u) - 1;
    kept_history_ = true;  // one without a history was saved as no run at all
    last_frame_ = kept.last_frame;
    last_width_ = kept.last_width;
    last_height_ = kept.last_height;
    last_view_ = {.world_to_view = kept.last_world_to_view, .view_to_clip = kept.last_view_to_clip, .eye = kept.last_eye, .jitter = kept.last_jitter};
    nrd::CommonSettings common = {};
    common.resourceSize[0] = common.resourceSizePrev[0] = common.rectSize[0] = common.rectSizePrev[0] = static_cast<uint16_t>(width_);
    common.resourceSize[1] = common.resourceSizePrev[1] = common.rectSize[1] = common.rectSizePrev[1] = static_cast<uint16_t>(height_);
    common.isMotionVectorInWorldSpace = true;
    common.denoisingRange = denoising_range;
    common.timeDeltaBetweenFrames = fixed_frame_ms;
    common.frameIndex = last_frame_;
    nrd::SetCommonSettings(*instance_, common);
  }
#endif

 private:
  static constexpr nrd::Identifier IDENTIFIER = 1;
  // At most this many dispatches a request (with its clearing frame and the finishing pass).
  static constexpr UINT MAX_TABLES = 96;
  static constexpr size_t SIGMA_DATA_2 = 1;  // of its transient pool [NV: Sigma_ShadowTranslucency.hpp:23-25]
#if __has_include("rt_recorder_build.h")
  static constexpr size_t SIGMA_HISTORY = 4;  // behind it the history's lengths, from its permanent pool's one texture [NV: the same :17, :28-29]
#endif

  // Null: no memory.
  std::shared_ptr<Nrd12Texture> Make(DXGI_FORMAT format, uint32_t downsample, Nrd12Texture::Use use) {
    const std::array<uint32_t, 2> size = {std::max((width_ + downsample - 1) / downsample, 1u), std::max((height_ + downsample - 1) / downsample, 1u)};
    const bool together = shared_ != nullptr && use != Nrd12Texture::Use::ALONE;
    if (together) {
      if (std::shared_ptr<Nrd12Texture> texture = shared_->Find(use, format, size, transient_)) return texture;
    }
    const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Width = size[0],
        .Height = size[1],
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        .Format = format,
        .SampleDesc = {.Count = 1},
        .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
    };
    const auto texture = std::make_shared<Nrd12Texture>(Nrd12Texture{.format = format, .use = use, .size = size});
    if (FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr,
                                                IID_PPV_ARGS(texture->resource.GetAddressOf())))) {
      return nullptr;
    }
    if (together) {
      shared_->Put(texture);
    }
    return texture;
  }
  // The `Add`ed one; an empty one where there is none.
  Nrd12Texture* Own(nrd::ResourceType type) {
    std::shared_ptr<Nrd12Texture>& texture = own_[type];
    if (!texture) {
      texture = std::make_shared<Nrd12Texture>();
    }
    return texture.get();
  }
  static D3D12_RESOURCE_BARRIER Transitioned(Nrd12Texture* texture, D3D12_RESOURCE_STATES after) {
    const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                            .Transition = {.pResource = texture->resource.Get(),
                                                           .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                           .StateBefore = texture->state,
                                                           .StateAfter = after}};
    texture->state = after;
    return barrier;
  }
  // Before a finishing pass where this frame's Run refused: the heap, the root signature and `slot`'s first table, which Run sets only when it
  // goes through.
  void BindWithoutRun(ID3D12GraphicsCommandList* list, UINT slot) {
    slot_ = slot;
    next_table_ = 0;
    ID3D12DescriptorHeap* heaps[] = {heap_.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root_.Get());
  }
  // The last Run's camera, where the positions are: world to view is a rotation and a translation (Run), and the camera is the
  // translation taken back through the rotation.
  std::array<float, 3> LastCamera() const {
    const std::array<float, 16>& view = last_view_.world_to_view;
    std::array<float, 3> camera = {};
    for (size_t axis = 0; axis < camera.size(); ++axis) {
      camera[axis] = -((view[axis * 4] * view[12]) + (view[(axis * 4) + 1] * view[13]) + (view[(axis * 4) + 2] * view[14]));
    }
    return camera;
  }
  UINT TableStart() { return ((slot_ * MAX_TABLES) + next_table_++) * (srv_count_ + uav_count_); }
  D3D12_CPU_DESCRIPTOR_HANDLE Cpu(UINT index) const { return {heap_->GetCPUDescriptorHandleForHeapStart().ptr + (SIZE_T{index} * descriptor_size_)}; }
  D3D12_GPU_DESCRIPTOR_HANDLE Gpu(UINT index) const { return {heap_->GetGPUDescriptorHandleForHeapStart().ptr + (uint64_t{index} * descriptor_size_)}; }
  void Shown(Nrd12Texture* texture, UINT table, UINT place, std::vector<D3D12_RESOURCE_BARRIER>* barriers) const {
    if (texture->state != D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE) barriers->push_back(Transitioned(texture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE));
    const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = texture->format, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                  .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
    device_->CreateShaderResourceView(texture->resource.Get(), &view, Cpu(table + place));
  }
  void Written(Nrd12Texture* texture, UINT table, UINT place, std::vector<D3D12_RESOURCE_BARRIER>* barriers) const {
    if (texture->state == D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
      barriers->push_back({.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV, .UAV = {.pResource = texture->resource.Get()}});
    } else {
      barriers->push_back(Transitioned(texture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS));
    }
    const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = texture->format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
    device_->CreateUnorderedAccessView(texture->resource.Get(), nullptr, &view, Cpu(table + srv_count_ + place));
  }

  ID3D12Device* device_ = nullptr;
  nrd::Instance* instance_ = nullptr;
  ComPtr<ID3D12RootSignature> root_;
  std::vector<ComPtr<ID3D12PipelineState>> pipelines_;
  ComPtr<ID3D12PipelineState> finish_;
  ComPtr<ID3D12DescriptorHeap> heap_;
  ComPtr<ID3D12Resource> constants_;
  uint8_t* constants_data_ = nullptr;
  NrdSharedTextures* shared_ = nullptr;
  std::vector<std::shared_ptr<Nrd12Texture>> permanent_;
  std::vector<std::shared_ptr<Nrd12Texture>> transient_;
  std::map<nrd::ResourceType, std::shared_ptr<Nrd12Texture>> own_;
  uint32_t clear_ = UINT32_MAX;  // the pipeline of NRD's clear of a float texture (SIGMA's denoiser alone)
  UINT slots_ = 0;
  UINT slot_ = 0;
  UINT next_table_ = 0;
  UINT srv_count_ = 0;
  UINT uav_count_ = 0;
  UINT descriptor_size_ = 0;
  uint32_t constants_size_ = 0;
  uint32_t width_ = 0;
  uint32_t height_ = 0;
  uint32_t runs_ = 0;  // 0: none yet
  uint32_t frames_since_reset_ = 0;
  bool kept_history_ = true;  // keeps_history at the last Run
  uint32_t last_frame_ = 0;
  uint32_t last_width_ = 0;
  uint32_t last_height_ = 0;
  NrdView last_view_;
#if defined(CONTROL_NRD_TWICE)
  bool second_call_ = false;
#endif
};

}  // namespace twattila::dlaa_helper
#endif  // RENODX_NRD
