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
#include <string>
#include <string_view>
#include <vector>

#include "../nrd_settings.hpp"
#include "./root_signature.hpp"
#include "rt_nrd_pair.h"

namespace twattila::dlaa_helper {

#if __has_include("rt_recorder_build.h")
// Tests: a planted fault of SIGMA's wiring and of the pair's inputs (RENODX_TW_TEST_SIGMA_FAULT=<name>; pair_*), one build for them all.
inline bool SigmaFault(std::wstring_view name) {
  static const std::wstring planted = [] {
    std::array<wchar_t, 64> value = {};
    GetEnvironmentVariableW(L"RENODX_TW_TEST_SIGMA_FAULT", value.data(), static_cast<DWORD>(value.size()));
    return std::wstring(value.data());
  }();
  return planted == name;
}
// The same around the pair (RENODX_TW_TEST_PAIR_FAULT; rt_d3d12.hpp): `unset` the paths' shine comes and the pair is not told, so it stays raw;
// `last` the pair is told by the last frame's word; `water` NRD's water by ReSTIR PT's own kernel; `camera` NRD refuses each frame.
inline bool PairFault(std::wstring_view name) {
  static const std::wstring planted = [] {
    std::array<wchar_t, 64> value = {};
    GetEnvironmentVariableW(L"RENODX_TW_TEST_PAIR_FAULT", value.data(), static_cast<DWORD>(value.size()));
    return std::wstring(value.data());
  }();
  return planted == name;
}
#else
constexpr bool SigmaFault(std::wstring_view) { return false; }
constexpr bool PairFault(std::wstring_view) { return false; }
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

  // The denoiser, its pools and pipelines at `width` x `height`, for `slots` requests at once; `finish_code`: a compute
  // shader of the caller's on this root signature (t and u registers from 0; FinishSh's constants b0, space1). `error`: why not.
  // `kept`: this denoiser's programs where it was made before on this device (empty: made here, and put there).
  bool Create(ID3D12Device* device, nrd::Denoiser denoiser, UINT slots, uint32_t width, uint32_t height, const void* finish_code, size_t finish_bytes,
              std::string* error, Programs* kept = nullptr) {
    device_ = device;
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
    if (kept != nullptr && kept->finish) {
      root_ = kept->root;
      pipelines_ = kept->pipelines;
      finish_ = kept->finish;
    } else {
      std::array<D3D12_DESCRIPTOR_RANGE, 2> ranges = {{
          {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = srv_count_, .BaseShaderRegister = desc.resourcesBaseRegisterIndex,
           .RegisterSpace = desc.resourcesSpaceIndex, .OffsetInDescriptorsFromTableStart = 0},
          {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = uav_count_, .BaseShaderRegister = desc.resourcesBaseRegisterIndex,
           .RegisterSpace = desc.resourcesSpaceIndex, .OffsetInDescriptorsFromTableStart = srv_count_},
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
      if (std::string why; FAILED(MakeRootSignature(device_, root_desc, root_.GetAddressOf(), &why))) {
        *error = "NRD: its root signature failed (" + why + ")";
        return false;
      }
      const auto pipeline = [&](const void* code, size_t bytes, ComPtr<ID3D12PipelineState>* state) {
        const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = root_.Get(), .CS = {.pShaderBytecode = code, .BytecodeLength = bytes}};
        if (FAILED(device_->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(state->GetAddressOf())))) return false;
        (*state)->SetName(L"NRD program");
        return true;
      };
      pipelines_.resize(desc.pipelinesNum);
      for (uint32_t index = 0; index < desc.pipelinesNum; ++index) {
        const nrd::ComputeShaderDesc& shader = desc.pipelines[index].computeShaderDXIL;
        if (shader.bytecode == nullptr || !pipeline(shader.bytecode, shader.size, &pipelines_[index])) {
          *error = "NRD: pipeline " + std::string(desc.pipelines[index].shaderIdentifier) + " failed";
          return false;
        }
      }
      if (!pipeline(finish_code, finish_bytes, &finish_)) {
        *error = "NRD: the finishing pass's pipeline failed";
        return false;
      }
      if (kept != nullptr) {
        *kept = {.root = root_, .pipelines = pipelines_, .finish = finish_};
      }
    }
    if (promote_float16_to_32) {
      // NRD reads its history through a linear sampler, which D3D12 leaves optional for 32-bit formats: refused by the GPU = 16 bits.
      for (const DXGI_FORMAT format : {DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT}) {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT support = {.Format = format};
        if (FAILED(device_->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support))) || (support.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE) == 0) {
          promote_float16_to_32 = false;
        }
      }
    }
    const auto pool = [&](const nrd::TextureDesc* textures, uint32_t count, std::vector<Texture>* made) {
      made->resize(count);
      for (uint32_t index = 0; index < count; ++index) {
        if (!Make(Promoted(NRD_FORMATS[static_cast<size_t>(textures[index].format)]), textures[index].downsampleFactor, &(*made)[index])) return false;
      }
      return true;
    };
    if (!pool(desc.permanentPool, desc.permanentPoolSize, &permanent_) || !pool(desc.transientPool, desc.transientPoolSize, &transient_)) {
      *error = "NRD: its textures failed (no memory)";
      return false;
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
    constants_->SetName(L"NRD constants");
    descriptor_size_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    return true;
  }

  // An input or output of the denoiser's, a texture of this object's: the size over `downsample`. Null: no memory. An output's own format can
  // be wider than `format` (promote_float16_to_32): a view takes the texture's.
  ID3D12Resource* Add(nrd::ResourceType type, DXGI_FORMAT format, uint32_t downsample = 1) {
    Texture& texture = own_[type];
    if (type >= nrd::ResourceType::OUT_DIFF_RADIANCE_HITDIST) {
      format = Promoted(format);
    }
    return Make(format, downsample, &texture) ? texture.resource.Get() : nullptr;
  }

  // An `Add`ed one (null: none of that type).
  [[nodiscard]] ID3D12Resource* Added(nrd::ResourceType type) const {
    const auto found = own_.find(type);
    return (found != own_.end() ? found->second.resource.Get() : nullptr);
  }
  [[nodiscard]] D3D12_RESOURCE_STATES StateOf(nrd::ResourceType type) const { return own_.at(type).state; }

  // This frame's dispatches on `list`, once a frame with a history (they take its descriptor heap and root signature: the caller sets
  // its own again). `view_projection`: the camera's registers (clip = dot(position, row)) for places from `eye` (0: from the
  // map's origin); `drawn_jitter`: how far the picture
  // was drawn beside it, over the rect, x right, y down (0: not at all, or its rows hold it); `settings`: the denoiser's.
  // `Add`ed inputs hold this frame's data, in UAV or SRV state as this object last left them (all textures start as
  // UAVs). `screen_motion`: the caller's IN_MV in place of the `Add`ed one (RG16F, RG32F, RGBA16F or RGBA32F [NV: NRDDescs.h
  // IN_MV "RG16f+"], viewed in its own format; the rect's pixels to where each pixel
  // was last frame, without the jitter; in NON_PIXEL_SHADER_RESOURCE through Run); null: none but the camera's. `motion_depth`: its
  // z holds each pixel's view depth last frame less this one's, in the units of IN_VIEWZ. NRD reads z without it too (float3, times
  // motionVectorScale.z = 0 then): it must stay finite (an older add-on's typed store fills it with a copy of x / y, which
  // aa_dlaa_prepare keeps finite).
  // `confidence`: how much of the history holds, the matte light's and the shine's (IN_DIFF_CONFIDENCE, IN_SPEC_CONFIDENCE; the caller's,
  // R8_UNORM, of any size, over the last frame's picture [NV: NRDDescs.h:54-55]; in NON_PIXEL_SHADER_RESOURCE through Run); null: none.
  // `threshold_mix`: where the depth test takes disocclusionThresholdAlternate, 0 to 1 (IN_DISOCCLUSION_THRESHOLD_MIX, as the confidence; NRD
  // then leaves its own for strandMaterialID out [NV: NRDSettings.h:151]); null: none.
  // `restart`: this frame resets every denoiser's history (NRD-Sample's global reset, CLEAR_AND_RESTART [NV:
  // main :3481]). A new rect size continues it: NRD reprojects from rectSizePrev [NV: main :3472-3473, :3481].
  bool Run(ID3D12GraphicsCommandList* list, UINT slot, const std::array<float, 16>& view_projection, const std::array<float, 4>& eye,
           const std::array<float, 2>& drawn_jitter, uint32_t frame,
           bool restart, uint32_t width, uint32_t height, float units_per_metre, const void* settings, ID3D12Resource* screen_motion,
           bool motion_depth,
           const std::array<ID3D12Resource*, 2>& confidence = {}, ID3D12Resource* threshold_mix = nullptr) {
    const bool first = runs_ == 0;
    nrd::CommonSettings common = {};
    NrdView view = {};
    if (!NrdCamera(view_projection, eye, drawn_jitter, width, height, first ? nullptr : &last_view_, &view, &common)) return false;
    // The one that brings the history back restarts: the output holds another light's shadow by then, which SIGMA's copy takes as last frame's.
    const uint32_t frames_since_reset = (keeps_history ? FramesSinceReset(frame, restart || (!kept_history_ && !SigmaFault(L"no_restart"))) : 0u);
    const bool screen_space = screen_motion != nullptr;
    NrdCommon({.textures = {width_, height_},
               .rect = {width, height},
               .last_rect = {first ? width : last_width_, first ? height : last_height_},
               .units_per_metre = units_per_metre,
               .screen_motion = screen_space,
               .motion_depth = motion_depth,
               .index = frame,  // one number for every denoiser of a frame [NV: main :3480; RTXPT Sample.cpp:3625] (R-2917)
               .since_reset = frames_since_reset,
               .denoising_range = denoising_range,
               .fixed_ms = fixed_frame_ms},
              &common);
    if (!keeps_history) {
      common.accumulationMode = nrd::AccumulationMode::CONTINUE;  // NRD's own first use clears all the same [NV: InstanceImpl.cpp:258-259]
    }
#if __has_include("rt_recorder_build.h")
    AddTestSettings(&common);
#endif
    const bool confident = confidence[0] != nullptr && confidence[1] != nullptr;
    common.isHistoryConfidenceAvailable = confident;
    common.isDisocclusionThresholdMixAvailable = threshold_mix != nullptr;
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
        || first_table + dispatch_count + 1 > MAX_TABLES) {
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
    Texture screen_motion_texture = {.resource = screen_motion, .format = (screen_space ? screen_motion->GetDesc().Format : DXGI_FORMAT_UNKNOWN),
                                     .state = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
    std::array<Texture, 2> confidence_textures;
    for (size_t lobe = 0; lobe < confidence.size(); ++lobe) {
      confidence_textures[lobe] = {.resource = confidence[lobe], .format = DXGI_FORMAT_R8_UNORM, .state = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
    }
    Texture threshold_mix_texture = {.resource = threshold_mix, .format = DXGI_FORMAT_R8_UNORM, .state = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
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
          Texture& texture = (item.type == nrd::ResourceType::PERMANENT_POOL)                    ? permanent_[item.indexInPool]
                             : (item.type == nrd::ResourceType::TRANSIENT_POOL)                  ? transient_[item.indexInPool]
                             : (item.type == nrd::ResourceType::IN_MV && screen_space)           ? screen_motion_texture
                             : (item.type == nrd::ResourceType::IN_DIFF_CONFIDENCE && confident) ? confidence_textures[0]
                             : (item.type == nrd::ResourceType::IN_SPEC_CONFIDENCE && confident) ? confidence_textures[1]
                             : (item.type == nrd::ResourceType::IN_DISOCCLUSION_THRESHOLD_MIX)   ? threshold_mix_texture
                                                                                                 : own_[item.type];
          if (item.descriptorType == nrd::DescriptorType::TEXTURE) {
            Shown(&texture, table, srv++, &barriers);
          } else {
            Written(&texture, table, uav++, &barriers);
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
      // A restart clears every texture REBLUR binds for writing, its motion too, which it only reads [NV: InstanceImpl.cpp:173-204,
      // :526-546; REBLUR_TemporalStabilization.cs.hlsl:65]. The frame's other denoisers read the caller's, so it stays, as with NRD 3.9.2,
      // which binds it as an input [NV: KickstartRT RenderPass_Denoising.cpp:714, one motion, a restart for each denoiser]. [OURS OP-535:
      // only the place: NRD 4 kept the binding of a feature it took out (UPDATE.md:127, :345), so the clear is left out here.]
      if (screen_space && dispatch.resourcesNum == 1 && dispatch.resources[0].type == nrd::ResourceType::IN_MV) continue;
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
      const bool again = Run(list, slot, view_projection, eye, drawn_jitter, frame, restart, width, height, units_per_metre, settings, screen_motion, motion_depth, confidence, threshold_mix);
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
    Shown(&own_[output], table, 0, &barriers);
    if (shown != nullptr) {
      device_->CreateShaderResourceView(shown, &shown_view, Cpu(table + 1));
    } else {
      Shown(&own_[nrd::ResourceType::IN_VIEWZ], table, 1, &barriers);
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
  // both readable now, t4 this object's IN_VIEWZ, u0 `written` (R16G16B16A16_FLOAT, a UAV now). By the last Run's camera. `sheets`: the light
  // came through cloth too, `seen_cloth` (R8_UNORM, a UAV now, or null) with the pixels that show some without a mark in `normals`.
  void FinishSh(ID3D12GraphicsCommandList* list, ID3D12Resource* positions, const D3D12_SHADER_RESOURCE_VIEW_DESC& positions_view, ID3D12Resource* normals,
                ID3D12Resource* written, uint32_t width, uint32_t height, uint32_t scale, bool sheets, ID3D12Resource* seen_cloth) {
    assert(srv_count_ >= 6);
    const UINT table = TableStart();
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    Shown(&own_[nrd::ResourceType::OUT_DIFF_SH0], table, 0, &barriers);
    device_->CreateShaderResourceView(positions, &positions_view, Cpu(table + 1));
    Shown(&own_[nrd::ResourceType::OUT_DIFF_SH1], table, 2, &barriers);
    device_->CreateShaderResourceView(normals, nullptr, Cpu(table + 3));
    Shown(&own_[nrd::ResourceType::IN_VIEWZ], table, 4, &barriers);
    constexpr D3D12_SHADER_RESOURCE_VIEW_DESC CLOTH_VIEW = {.Format = DXGI_FORMAT_R8_UNORM, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                            .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
    device_->CreateShaderResourceView(seen_cloth, &CLOTH_VIEW, Cpu(table + 5));
    if (seen_cloth != nullptr) {
      barriers.push_back({.Transition = {.pResource = seen_cloth, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                         .StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS, .StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE}});
    }
    if (!barriers.empty()) list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    const D3D12_UNORDERED_ACCESS_VIEW_DESC written_view = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
    device_->CreateUnorderedAccessView(written, nullptr, &written_view, Cpu(table + srv_count_));
    struct {  // rt_nrd_finish_sh.hlsl Resolve
      std::array<float, 4> depth_row;
      std::array<float, 3> camera;
      uint32_t scale;
      std::array<uint32_t, 2> grid;
      std::array<uint32_t, 2> pixels;
      uint32_t sheets;
    } resolve = {.camera = LastCamera(), .scale = scale, .grid = {last_width_, last_height_}, .pixels = {width, height}, .sheets = sheets ? 1u : 0u};
    const std::array<float, 16>& view = last_view_.world_to_view;
    resolve.depth_row = {view[2], view[6], view[10], view[14]};
    const uint64_t offset = uint64_t{table / (srv_count_ + uav_count_)} * constants_size_;
    std::memcpy(constants_data_ + offset, &resolve, sizeof(resolve));
    list->SetComputeRootConstantBufferView(0, constants_->GetGPUVirtualAddress() + offset);
    list->SetComputeRootDescriptorTable(1, Gpu(table));
    list->SetPipelineState(finish_.Get());
    list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    barriers = {{.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV}};
    if (seen_cloth != nullptr) {
      barriers.push_back({.Transition = {.pResource = seen_cloth, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                         .StateBefore = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, .StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS}});
    }
    list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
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
    Shown(&own_[nrd::ResourceType::OUT_SPEC_RADIANCE_HITDIST], table, 0, &barriers);
    Shown(&own_[nrd::ResourceType::IN_VIEWZ], table, 1, &barriers);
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

  // FinishPair's other program (rt_nrd_finish.hlsl NRD_FINISH_PARTS), made at the first ask; false: it can not be made (asked once).
  bool MakePartsFinish(const void* code, size_t bytes) {
    if (!finish_parts_ && !finish_parts_failed_) {
      const D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {.pRootSignature = root_.Get(), .CS = {.pShaderBytecode = code, .BytecodeLength = bytes}};
      finish_parts_failed_ = FAILED(device_->CreateComputePipelineState(&desc, IID_PPV_ARGS(finish_parts_.ReleaseAndGetAddressOf())));
    }
    return finish_parts_ != nullptr;
  }

  // The finishing pass of the pair (rt_nrd_finish.hlsl NRD_FINISH_PAIR; REBLUR_DIFFUSE_SPECULAR), width x height: t0 / t1 this
  // object's two outputs (`denoised` off, or a Run that refused: its packed inputs), t2 its IN_VIEWZ, t3 `light_surface`
  // (RGBA32_UINT) and t4 `positions` (as `positions_view` says), both readable now; u0 `bounce` (R16G16B16A16_FLOAT) and u1
  // `light` (as `light_format`), UAVs now; null for what `flags` leave out. `ran`: this frame's Run on `list` returned true. `flags`:
  // rt_nrd_pair.h PAIR_*. `strength`: read with PAIR_PATHS alone, above 0 then (at 0 no light gets through the bounce: the
  // caller leaves PAIR_PATHS out and the torches come finished in `light`). `parts` (NRD_FINISH_PARTS, MakePartsFinish; the torches alone): the
  // matte light into `bounce`, the shine into `light`, both as `light_format`. With PAIR_PATHS_SHINE (null without): t5 `specular_f0`
  // (R8G8B8A8_UNORM), readable now, and u2 `reflection` (R16G16B16A16_FLOAT), a UAV now, which gets the shine. With PAIR_MIRRORS (null without): t6 to
  // t8 `mirrors`, the mirrors' motion and two colours as the front left them (R32G32B32A32_FLOAT, R32_UINT twice), readable now.
  void FinishPair(ID3D12GraphicsCommandList* list, UINT slot, bool ran, bool denoised, ID3D12Resource* light_surface, ID3D12Resource* positions,
                  const D3D12_SHADER_RESOURCE_VIEW_DESC& positions_view, ID3D12Resource* bounce, ID3D12Resource* light, DXGI_FORMAT light_format,
                  uint32_t width, uint32_t height, float strength, uint32_t flags, bool parts = false, ID3D12Resource* specular_f0 = nullptr,
                  ID3D12Resource* reflection = nullptr, const std::array<ID3D12Resource*, 3>& mirrors = {}) {
    assert(srv_count_ >= 9 && uav_count_ >= 3 && ((flags & PAIR_PATHS) == 0 || strength > 0.f) && (!parts || (finish_parts_ && (flags & PAIR_PATHS) == 0)));
    assert((flags & PAIR_MIRRORS) == 0 || ((flags & PAIR_PATHS_SHINE) != 0 && std::ranges::count(mirrors, nullptr) == 0));
    assert((flags & PAIR_PATHS_SHINE) == 0 || ((flags & PAIR_PATHS) != 0 && specular_f0 != nullptr && reflection != nullptr));
    if (!ran) BindWithoutRun(list, slot);
    const UINT table = TableStart();
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    Shown(&own_[(ran && denoised) ? nrd::ResourceType::OUT_DIFF_RADIANCE_HITDIST : nrd::ResourceType::IN_DIFF_RADIANCE_HITDIST], table, 0, &barriers);
    Shown(&own_[(ran && denoised) ? nrd::ResourceType::OUT_SPEC_RADIANCE_HITDIST : nrd::ResourceType::IN_SPEC_RADIANCE_HITDIST], table, 1, &barriers);
    Shown(&own_[nrd::ResourceType::IN_VIEWZ], table, 2, &barriers);
    const D3D12_SHADER_RESOURCE_VIEW_DESC surface_view = {.Format = DXGI_FORMAT_R32G32B32A32_UINT,
                                                          .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                          .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                          .Texture2D = {.MipLevels = 1}};
    device_->CreateShaderResourceView(light_surface, &surface_view, Cpu(table + 3));
    device_->CreateShaderResourceView(positions, &positions_view, Cpu(table + 4));
    const D3D12_SHADER_RESOURCE_VIEW_DESC f0_view = {.Format = DXGI_FORMAT_R8G8B8A8_UNORM, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                     .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
    device_->CreateShaderResourceView(specular_f0, &f0_view, Cpu(table + 5));
    for (UINT plane = 0; plane < mirrors.size(); ++plane) {
      const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = (plane == 0) ? DXGI_FORMAT_R32G32B32A32_FLOAT : DXGI_FORMAT_R32_UINT, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                    .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
      device_->CreateShaderResourceView(mirrors[plane], &view, Cpu(table + 6 + plane));
    }
    if (!barriers.empty()) list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    const D3D12_UNORDERED_ACCESS_VIEW_DESC reflection_view = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
    device_->CreateUnorderedAccessView(reflection, nullptr, &reflection_view, Cpu(table + srv_count_ + 2));
    const D3D12_UNORDERED_ACCESS_VIEW_DESC bounce_view = {.Format = (parts ? light_format : DXGI_FORMAT_R16G16B16A16_FLOAT), .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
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
    const auto& program = (parts ? finish_parts_ : finish_);
    list->SetPipelineState(program.Get());
    list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    const D3D12_RESOURCE_BARRIER uav_barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
    list->ResourceBarrier(1, &uav_barrier);
  }

  // The inputs (and output: its contents stay) back to UAVs for the caller's passes before the next Run.
  void ToWritten(ID3D12GraphicsCommandList* list) {
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    for (auto& [type, texture] : own_) {
      if (texture.state != D3D12_RESOURCE_STATE_UNORDERED_ACCESS) barriers.push_back(Transitioned(&texture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS));
    }
    if (!barriers.empty()) list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
  }

  // This denoiser's textures' memory (pools and own), for the status.
  uint64_t Bytes() const {
    uint64_t bytes = 0;
    const auto add = [&](const Texture& texture) {
      if (!texture.resource) return;
      const D3D12_RESOURCE_DESC desc = texture.resource->GetDesc();
      bytes += device_->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
    };
    for (const Texture& texture : permanent_) add(texture);
    for (const Texture& texture : transient_) add(texture);
    for (const auto& [type, texture] : own_) add(texture);
    return bytes;
  }

  // NRD's 16-bit float textures in 32 bits, set before Create (RT_SCENE_NRD_EXACT): a 16-bit store cuts, and the history feeds the cut back
  // [NV: NRDIntegration.h:203-204 promoteFloat16to32, off as shipped; NRDIntegration.hpp:262-268]. The outputs (OUT_*) with them, for
  // REBLUR keeps its picture there between its passes [NV: NRD issue 83, its author: "when creating NRD resources, including internal ones,
  // you can replace RGBA16f to RGBA32f without problems"; NRDDescs.h "RGBA16f+"]. Off again after Create: the GPU does not filter such textures.
  bool promote_float16_to_32 = false;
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
  // A number between 0 and 1: that share of the picture from the left stays raw, the rest is denoised.
  bool passthrough = false;

  // The tests' part of a frame's settings: the raw share above, and for the pair (the one denoiser with both lobes), with
  // RENODX_TW_PLAY_NRD_INPUTS, NVIDIA's validation picture beside its inputs [NV: NRD 8f54396 README.md:541-578, NRDDescs.h:147-149,
  // NRDSettings.h:206-207; NRD-Sample NRDSample.cpp:2548, :3484]. A whole raw picture has none (Reblur.cpp:122-127 leaves before it).
  // RENODX_TW_TEST_SIGMA_FAULT=pair_*: wrong inputs that this picture must show.
  void AddTestSettings(nrd::CommonSettings* common) {
    static const float raw_share = [] {
      std::array<wchar_t, 16> value = {};
      GetEnvironmentVariableW(L"RENODX_TW_PLAY_NRD_PASSTHROUGH", value.data(), static_cast<DWORD>(value.size()));
      const float share = std::wcstof(value.data(), nullptr);
      return (share > 0.f && share < 1.f) ? share : 1.f;
    }();
    if (passthrough) {
      common->splitScreen = raw_share;
    }
    static const bool inputs_kept = GetEnvironmentVariableW(L"RENODX_TW_PLAY_NRD_INPUTS", nullptr, 0) != 0;
    if (!inputs_kept || Added(nrd::ResourceType::OUT_DIFF_RADIANCE_HITDIST) == nullptr || Added(nrd::ResourceType::OUT_SPEC_RADIANCE_HITDIST) == nullptr) return;
    // Once, before the first list that writes it: without a texture here Run would name an empty one of its own.
    if (Added(nrd::ResourceType::OUT_VALIDATION) == nullptr) {
      Add(nrd::ResourceType::OUT_VALIDATION, DXGI_FORMAT_R8G8B8A8_UNORM);
    }
    common->enableValidation = Added(nrd::ResourceType::OUT_VALIDATION) != nullptr;
    if (SigmaFault(L"pair_motion_sign")) {
      common->motionVectorScale[0] *= -1.f;
      common->motionVectorScale[1] *= -1.f;
    }
    if (SigmaFault(L"pair_matrix_jitter")) {  // the camera's jitter in the matrices, which must be free of it [NV: NRDSettings.h:97 "non jittered!"]
      common->viewToClipMatrix[8] += 2.f * common->cameraJitter[0] / static_cast<float>(common->rectSize[0]);
      common->viewToClipMatrix[9] -= 2.f * common->cameraJitter[1] / static_cast<float>(common->rectSize[1]);
      common->viewToClipMatrixPrev[8] += 2.f * common->cameraJitterPrev[0] / static_cast<float>(common->rectSizePrev[0]);
      common->viewToClipMatrixPrev[9] -= 2.f * common->cameraJitterPrev[1] / static_cast<float>(common->rectSizePrev[1]);
    }
    if (SigmaFault(L"pair_depth_unit")) {
      common->viewZScale = 25.f;
    }
    if (SigmaFault(L"pair_no_history")) {
      common->accumulationMode = nrd::AccumulationMode::CLEAR_AND_RESTART;
    }
  }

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
    for (const Texture& texture : permanent_) history.emplace_back(texture.resource.Get(), texture.state);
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
  struct Texture {
    ComPtr<ID3D12Resource> resource;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
  };
  static constexpr nrd::Identifier IDENTIFIER = 1;
  // At most this many dispatches a request (with its clearing frame and the finishing pass).
  static constexpr UINT MAX_TABLES = 96;

  DXGI_FORMAT Promoted(DXGI_FORMAT format) const {
    if (!promote_float16_to_32) return format;
    switch (format) {
      case DXGI_FORMAT_R16_FLOAT:
        return DXGI_FORMAT_R32_FLOAT;
      case DXGI_FORMAT_R16G16_FLOAT:
        return DXGI_FORMAT_R32G32_FLOAT;
      case DXGI_FORMAT_R16G16B16A16_FLOAT:
        return DXGI_FORMAT_R32G32B32A32_FLOAT;
      default:
        return format;
    }
  }
  bool Make(DXGI_FORMAT format, uint32_t downsample, Texture* texture) const {
    const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Width = std::max((width_ + downsample - 1) / downsample, 1u),
        .Height = std::max((height_ + downsample - 1) / downsample, 1u),
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        .Format = format,
        .SampleDesc = {.Count = 1},
        .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
    };
    texture->format = format;
    if (FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr,
                                                IID_PPV_ARGS(texture->resource.GetAddressOf())))) {
      return false;
    }
    texture->resource->SetName(L"NRD texture");
    return true;
  }
  static D3D12_RESOURCE_BARRIER Transitioned(Texture* texture, D3D12_RESOURCE_STATES after) {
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
  void Shown(Texture* texture, UINT table, UINT place, std::vector<D3D12_RESOURCE_BARRIER>* barriers) const {
    if (texture->state != D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE) barriers->push_back(Transitioned(texture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE));
    const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = texture->format, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                  .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
    device_->CreateShaderResourceView(texture->resource.Get(), &view, Cpu(table + place));
  }
  void Written(Texture* texture, UINT table, UINT place, std::vector<D3D12_RESOURCE_BARRIER>* barriers) const {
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
  ComPtr<ID3D12PipelineState> finish_parts_;  // MakePartsFinish's
  bool finish_parts_failed_ = false;
  ComPtr<ID3D12DescriptorHeap> heap_;
  ComPtr<ID3D12Resource> constants_;
  uint8_t* constants_data_ = nullptr;
  std::vector<Texture> permanent_;
  std::vector<Texture> transient_;
  std::map<nrd::ResourceType, Texture> own_;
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
