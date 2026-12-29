/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's adaptive light sampling (NEE-AT, RTXPT 303b408) on the card: its buffers, its own passes with their root signature
// and views, and their recording in rt_neeat_host.hpp's order. RtScene12 (rt_d3d12.hpp) says when, for which torches, and runs
// the passes that pick (rt_neeat_first.hlsl). The passes are NVIDIA's LightsBaker.hlsl, compiled unmodified by build.ps1 from
// a local copy (NVIDIA RTX SDKs License). This software contains source code provided by NVIDIA Corporation.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NEEAT_D3D12_HPP_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NEEAT_D3D12_HPP_

#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "./root_signature.hpp"
#include "./rt_neeat_host.hpp"

#include "rt_neeat_ClearFeedbackHistory.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ComputeProxyBaselineOffsets.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ComputeProxyCounts.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ComputeWeights.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_CreateProxyJobs.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ExecuteProxyJobs.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ProcessClusters.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ProcessFeedbackHistoryP0.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ProcessFeedbackHistoryP1a.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ProcessFeedbackHistoryP1b.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ProcessFeedbackHistoryP1b_high.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ProcessFeedbackHistoryP1b_ultra.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ProcessFeedbackHistoryP2.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ProcessFeedbackHistoryP2_high.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ProcessFeedbackHistoryP2_ultra.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ProcessFeedbackHistoryP3.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ProcessFeedbackHistoryP3_high.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ProcessFeedbackHistoryP3_ultra.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ProcessFeedbackHistoryPreFilterA.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ProcessFeedbackHistoryPreFilterB.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ResetLightProxyCounters.h"  // dxc -Fh (build.ps1)
#include "rt_neeat_ResetPastToCurrentHistory.h"  // dxc -Fh (build.ps1)

namespace twattila::dlaa_helper {

class Neeat12 {
 public:
  // The table of NVIDIA's passes: u0 to u19, t10 to t12, u125, u126. The pickers' ranges in space 2 (rt_neeat.hlsli,
  // rt_neeat_inputs.hlsl): t0 to t7, then u0 to u3.
  static constexpr UINT PASS_VIEWS = 25;
  static constexpr UINT PICK_READ_VIEWS = 8;
  static constexpr UINT PICK_WRITTEN_VIEWS = 4;
  // A trace's upload: the control buffer, then the torches' records, their extra records and the two maps, each with room for
  // all torches. The fires' lights behind them are written on the card.
  static constexpr uint64_t LIGHTS_OFFSET = (sizeof(nvidia::NEEAT::ControlData) + 255) / 256 * 256;
  static constexpr uint64_t LIGHTS_EX_OFFSET = LIGHTS_OFFSET + (uint64_t{MAX_LISTED_TORCHES} * sizeof(nvidia::PolymorphicLightInfo));
  static constexpr uint64_t TO_PREVIOUS_OFFSET = LIGHTS_EX_OFFSET + (uint64_t{MAX_LISTED_TORCHES} * sizeof(nvidia::PolymorphicLightInfoEx));
  static constexpr uint64_t TO_CURRENT_OFFSET = TO_PREVIOUS_OFFSET + (uint64_t{MAX_LISTED_TORCHES} * sizeof(uint32_t));
  static constexpr uint64_t UPLOAD_BYTES = TO_CURRENT_OFFSET + (uint64_t{MAX_LISTED_TORCHES} * sizeof(uint32_t));

  // The passes that read a tile's side or its list's places, built for the row of NEEAT_LIST_SIZES over Low, by that row less one (Low's are
  // in MakePipelines). Every other pass has one build for all rows [NV: LBC:125-138 makes all of its passes again].
  struct Pass {
    std::string_view entry;
    std::span<const unsigned char> code;
  };
  static inline const std::array<std::array<Pass, 3>, NEEAT_LIST_SIZES.size() - 1> SIZED_PASSES = {{
      {{{.entry = "ProcessFeedbackHistoryP1b", .code = RT_NEEAT_PROCESSFEEDBACKHISTORYP1B_HIGH},
        {.entry = "ProcessFeedbackHistoryP2", .code = RT_NEEAT_PROCESSFEEDBACKHISTORYP2_HIGH},
        {.entry = "ProcessFeedbackHistoryP3", .code = RT_NEEAT_PROCESSFEEDBACKHISTORYP3_HIGH}}},
      {{{.entry = "ProcessFeedbackHistoryP1b", .code = RT_NEEAT_PROCESSFEEDBACKHISTORYP1B_ULTRA},
        {.entry = "ProcessFeedbackHistoryP2", .code = RT_NEEAT_PROCESSFEEDBACKHISTORYP2_ULTRA},
        {.entry = "ProcessFeedbackHistoryP3", .code = RT_NEEAT_PROCESSFEEDBACKHISTORYP3_ULTRA}}},
  }};
  using SizedPipelines = std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>, 3>;

  NeeatState state;

  // NVIDIA's passes' pipelines, the lists at Low. False: this card or driver can not run one of them (they need shader model 6.5 with wave
  // operations and 16-bit types); none is kept then. `on_threads(count, make)`: calls make(0) to make(count - 1) on compiler
  // threads, back when all are done.
  bool MakePipelines(ID3D12Device* device, const auto& on_threads) {
    const std::array<D3D12_DESCRIPTOR_RANGE, 3> ranges = {{
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 20, .BaseShaderRegister = 0, .OffsetInDescriptorsFromTableStart = 0},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 3, .BaseShaderRegister = 10, .OffsetInDescriptorsFromTableStart = 20},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 2, .BaseShaderRegister = 125, .OffsetInDescriptorsFromTableStart = 23},
    }};
    const D3D12_ROOT_PARAMETER table = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                                        .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}};
    const D3D12_ROOT_SIGNATURE_DESC desc = {.NumParameters = 1, .pParameters = &table};
    if (FAILED(MakeRootSignature(device, desc, root_.GetAddressOf()))) return false;
    const std::array<Pass, 16> passes = {{
        {.entry = "ResetLightProxyCounters", .code = RT_NEEAT_RESETLIGHTPROXYCOUNTERS},
        {.entry = "ResetPastToCurrentHistory", .code = RT_NEEAT_RESETPASTTOCURRENTHISTORY},
        {.entry = "ComputeWeights", .code = RT_NEEAT_COMPUTEWEIGHTS},
        {.entry = "ProcessClusters", .code = RT_NEEAT_PROCESSCLUSTERS},
        {.entry = "ComputeProxyCounts", .code = RT_NEEAT_COMPUTEPROXYCOUNTS},
        {.entry = "ComputeProxyBaselineOffsets", .code = RT_NEEAT_COMPUTEPROXYBASELINEOFFSETS},
        {.entry = "CreateProxyJobs", .code = RT_NEEAT_CREATEPROXYJOBS},
        {.entry = "ExecuteProxyJobs", .code = RT_NEEAT_EXECUTEPROXYJOBS},
        {.entry = "ClearFeedbackHistory", .code = RT_NEEAT_CLEARFEEDBACKHISTORY},
        {.entry = "ProcessFeedbackHistoryPreFilterA", .code = RT_NEEAT_PROCESSFEEDBACKHISTORYPREFILTERA},
        {.entry = "ProcessFeedbackHistoryPreFilterB", .code = RT_NEEAT_PROCESSFEEDBACKHISTORYPREFILTERB},
        {.entry = "ProcessFeedbackHistoryP0", .code = RT_NEEAT_PROCESSFEEDBACKHISTORYP0},
        {.entry = "ProcessFeedbackHistoryP1a", .code = RT_NEEAT_PROCESSFEEDBACKHISTORYP1A},
        {.entry = "ProcessFeedbackHistoryP1b", .code = RT_NEEAT_PROCESSFEEDBACKHISTORYP1B},
        {.entry = "ProcessFeedbackHistoryP2", .code = RT_NEEAT_PROCESSFEEDBACKHISTORYP2},
        {.entry = "ProcessFeedbackHistoryP3", .code = RT_NEEAT_PROCESSFEEDBACKHISTORYP3},
    }};
    pipelines_.resize(passes.size());
    on_threads(passes.size(), [&](size_t index) {
      pipelines_[index] = {.entry = passes[index].entry, .state = MakePass(device, passes[index])};
    });
    if (std::ranges::any_of(pipelines_, [](const Pipeline& made) { return made.state == nullptr; })) pipelines_.clear();
    return Ready();
  }
  [[nodiscard]] bool Ready() const { return !pipelines_.empty(); }

  // One of its passes' pipelines, null where it can not be made; after MakePipelines on any thread.
  [[nodiscard]] Microsoft::WRL::ComPtr<ID3D12PipelineState> MakePass(ID3D12Device* device, const Pass& pass) const {
    const D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {.pRootSignature = root_.Get(), .CS = {.pShaderBytecode = pass.code.data(), .BytecodeLength = pass.code.size()}};
    Microsoft::WRL::ComPtr<ID3D12PipelineState> made;
    if (SUCCEEDED(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(made.GetAddressOf())))) {
      made->SetName(std::wstring(L"NEE-AT ").append(pass.entry.begin(), pass.entry.end()).c_str());
    }
    return made;
  }
  // SIZED_PASSES' pipelines of a row over Low, in their order, for MakeResources to ask for that row.
  void TakeSized(uint32_t list_size, SizedPipelines&& made) { sized_pipelines_[list_size - 1] = std::move(made); }
  [[nodiscard]] bool HasSized(uint32_t list_size) const { return list_size == 0 || sized_pipelines_[list_size - 1][0] != nullptr; }

  [[nodiscard]] bool Holds(uint32_t width, uint32_t height, uint32_t list_size) const {
    return !resources_.empty() && width_ == width && height_ == height && list_size_ == list_size;
  }
  // The lights its buffers have room for, NeeatSettings::light_room; the torches' without buffers.
  [[nodiscard]] uint32_t LightRoom() const { return light_room_; }
  // Of the frame's list, by their registers (NeeatResource): u1 the lights, u2 their extra records, u6 and u7 the two maps. Written while
  // Record's `record_fires` runs.
  [[nodiscard]] ID3D12Resource* ListBuffer(size_t slot) const { return resources_[slot].resource.Get(); }
  // The row of NEEAT_LIST_SIZES its buffers stand at: the one every reader of a frame's lists goes by. Low without buffers.
  [[nodiscard]] uint32_t ListSize() const { return list_size_; }

  // Its buffers for a render size, a row of NEEAT_LIST_SIZES and so many lights, in place of the old ones (no list on the card may still use those). `*bytes`: what they
  // take. False: no memory for them, none is kept.
  bool MakeResources(ID3D12Device* device, uint32_t width, uint32_t height, uint32_t list_size, uint32_t light_room, uint64_t* bytes) {
    Release();
    *bytes = 0;
    for (const NeeatResource& wanted : NeeatResources(width, height, list_size, light_room)) {
      const bool texture = wanted.kind == NeeatResource::Kind::TEXTURE;
      const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
      const D3D12_RESOURCE_DESC desc = {
          .Dimension = (texture ? D3D12_RESOURCE_DIMENSION_TEXTURE2D : D3D12_RESOURCE_DIMENSION_BUFFER),
          .Width = (texture ? wanted.width : (uint64_t{wanted.width} * wanted.stride)),
          .Height = (texture ? wanted.height : 1),
          .DepthOrArraySize = 1,
          .MipLevels = 1,
          .Format = (texture ? wanted.format : DXGI_FORMAT_UNKNOWN),
          .SampleDesc = {.Count = 1},
          .Layout = (texture ? D3D12_TEXTURE_LAYOUT_UNKNOWN : D3D12_TEXTURE_LAYOUT_ROW_MAJOR),
          .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
      };
      Resource& made = resources_.emplace_back(Resource{.about = wanted});
      // The textures stay writable between lists; the buffers fall back to COMMON after each.
      if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                 (texture ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : D3D12_RESOURCE_STATE_COMMON), nullptr,
                                                 IID_PPV_ARGS(made.resource.GetAddressOf())))) {
        Release();
        return false;
      }
      made.resource->SetName(std::wstring(L"NEE-AT ").append(wanted.name, wanted.name + std::strlen(wanted.name)).c_str());
      *bytes += device->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
    }
    width_ = width;
    height_ = height;
    list_size_ = list_size;
    light_room_ = light_room;
    return true;
  }

  void Release() {
    resources_.clear();
    list_size_ = 0;
    light_room_ = MAX_LISTED_TORCHES;
    state.Forget();
  }

  // Every view of its two tables from `passes` (PASS_VIEWS) and `picks` (PICK_READ_VIEWS, then PICK_WRITTEN_VIEWS) on, null
  // ones without its buffers.
  void WriteViews(ID3D12Device* device, D3D12_CPU_DESCRIPTOR_HANDLE passes, D3D12_CPU_DESCRIPTOR_HANDLE picks) const {
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    const auto at = [step](D3D12_CPU_DESCRIPTOR_HANDLE start, UINT index) { return D3D12_CPU_DESCRIPTOR_HANDLE{start.ptr + (SIZE_T{index} * step)}; };
    const auto read = [&](const Resource* made, D3D12_CPU_DESCRIPTOR_HANDLE handle, const NeeatResource& about) {
      D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = about.format, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                              .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
      if (about.kind != NeeatResource::Kind::TEXTURE) {
        view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        view.Buffer = {.NumElements = about.width, .StructureByteStride = (about.kind == NeeatResource::Kind::STRUCTURED ? about.stride : 0)};
      }
      device->CreateShaderResourceView((made != nullptr ? made->resource.Get() : nullptr), &view, handle);
    };
    const auto written = [&](const Resource* made, D3D12_CPU_DESCRIPTOR_HANDLE handle, const NeeatResource& about) {
      D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = about.format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
      if (about.kind != NeeatResource::Kind::TEXTURE) {
        view.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
        view.Buffer = {.NumElements = about.width, .StructureByteStride = (about.kind == NeeatResource::Kind::STRUCTURED ? about.stride : 0),
                       .Flags = (about.kind == NeeatResource::Kind::RAW ? D3D12_BUFFER_UAV_FLAG_RAW : D3D12_BUFFER_UAV_FLAG_NONE)};
      }
      device->CreateUnorderedAccessView((made != nullptr ? made->resource.Get() : nullptr), nullptr, &view, handle);
    };
    // The sky's map and picture, the two debug pictures: no sky is in the list, nothing is drawn (NeeatResources).
    constexpr NeeatResource NONE = {.name = "", .kind = NeeatResource::Kind::TEXTURE, .format = DXGI_FORMAT_R32_UINT};
    constexpr NeeatResource NO_PICTURE = {.name = "", .kind = NeeatResource::Kind::TEXTURE, .format = DXGI_FORMAT_R16G16B16A16_FLOAT};
    written(nullptr, at(passes, 10), NONE);
    read(nullptr, at(passes, 22), NO_PICTURE);
    written(nullptr, at(passes, 23), NO_PICTURE);
    written(nullptr, at(passes, 24), NO_PICTURE);
    read(nullptr, at(picks, PICK_READ_VIEWS - 1), NONE);
    const std::vector<NeeatResource> all = NeeatResources(std::max(width_, 1u), std::max(height_, 1u), list_size_, light_room_);
    for (size_t index = 0; index < all.size(); ++index) {
      const NeeatResource& about = all[index];
      const Resource* made = (resources_.empty() ? nullptr : &resources_[index]);
      const bool input = index >= FIRST_INPUT;  // t10, t11
      if (input) {
        read(made, at(passes, 20 + about.slot - 10), about);
        written(made, at(picks, PICK_READ_VIEWS + 2 + about.slot - 10), about);
      } else {
        written(made, at(passes, about.slot), about);
      }
      if (const auto pick = std::ranges::find(READ_BY_PICKS, about.slot); !input && pick != READ_BY_PICKS.end()) {
        read(made, at(picks, static_cast<UINT>(pick - READ_BY_PICKS.begin())), about);
      }
      if (!input && (about.slot == VOTE_WEIGHT || about.slot == VOTE_LIGHT)) written(made, at(picks, PICK_READ_VIEWS + about.slot - VOTE_WEIGHT), about);
    }
  }

  // The frame's lists: its early passes, the torches' records from `upload` in their place, its late passes, after which the
  // passes that pick may read them. Before it rt_neeat_inputs.hlsl wrote this frame's depth and motion. Leaves its own root
  // signature on the list; the views' heap is set and `table` is WriteViews' `passes`. `record_fires()`: in a frame with fires,
  // records the passes that write the lights and maps behind the torches' (rt_fire_lights.hlsl), with a root signature of its own.
  void Record(ID3D12GraphicsCommandList* list, const NeeatFrame& frame, D3D12_GPU_DESCRIPTOR_HANDLE table, ID3D12Resource* upload, const auto& record_fires) {
    const uint32_t torches = frame.control.AnalyticLightCount;
    constexpr D3D12_RESOURCE_STATES WRITTEN = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    constexpr D3D12_RESOURCE_STATES READ = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    constexpr D3D12_RESOURCE_STATES COPIED = D3D12_RESOURCE_STATE_COPY_DEST;
    const auto change = [&](std::span<const uint32_t> slots, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
      std::vector<D3D12_RESOURCE_BARRIER> barriers;
      for (const uint32_t slot : slots) {
        barriers.push_back({.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                            .Transition = {.pResource = resources_[slot].resource.Get(), .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = before, .StateAfter = after}});
      }
      list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    };
    std::vector<uint32_t> buffers;
    for (uint32_t index = 0; index < resources_.size(); ++index) {
      if (resources_[index].about.kind != NeeatResource::Kind::TEXTURE) buffers.push_back(index);
    }
    constexpr std::array<uint32_t, 1> CONTROL = {0};
    change(buffers, D3D12_RESOURCE_STATE_COMMON, WRITTEN);
    change(CONTROL, WRITTEN, COPIED);
    list->CopyBufferRegion(resources_[0].resource.Get(), 0, upload, 0, sizeof(frame.control));
    change(CONTROL, COPIED, WRITTEN);
    const auto bind = [&] {
      list->SetComputeRootSignature(root_.Get());
      list->SetComputeRootDescriptorTable(0, table);
    };
    bind();
    const D3D12_RESOURCE_BARRIER uav_barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
    const auto run = [&](const std::vector<NeeatStep>& steps) {
      for (const NeeatStep& step : steps) {
        if (step.barrier) list->ResourceBarrier(1, &uav_barrier);
        if (step.entry == nullptr) {
          // u1, u2, u6, u7: the torches, their extra records, the two maps.
          constexpr std::array<uint32_t, 4> SENT = {1, 2, 6, 7};
          change(SENT, WRITTEN, COPIED);
          list->CopyBufferRegion(resources_[1].resource.Get(), 0, upload, LIGHTS_OFFSET, uint64_t{torches} * sizeof(nvidia::PolymorphicLightInfo));
          list->CopyBufferRegion(resources_[2].resource.Get(), 0, upload, LIGHTS_EX_OFFSET, uint64_t{torches} * sizeof(nvidia::PolymorphicLightInfoEx));
          list->CopyBufferRegion(resources_[6].resource.Get(), 0, upload, TO_PREVIOUS_OFFSET, uint64_t{torches} * sizeof(uint32_t));
          if (frame.past_torches != 0) {
            list->CopyBufferRegion(resources_[7].resource.Get(), 0, upload, TO_CURRENT_OFFSET, uint64_t{frame.past_torches} * sizeof(uint32_t));
          }
          change(SENT, COPIED, WRITTEN);
          if (frame.control.TriangleLightCount != 0) {
            record_fires();
            bind();
          }
          continue;
        }
        const std::string_view entry = step.entry;
        ID3D12PipelineState* pipeline = std::ranges::find(pipelines_, entry, &Pipeline::entry)->state.Get();
        if (list_size_ != 0) {
          const std::array<Pass, 3>& passes = SIZED_PASSES[list_size_ - 1];
          if (const auto sized = std::ranges::find(passes, entry, &Pass::entry); sized != passes.end()) {
            pipeline = sized_pipelines_[list_size_ - 1][sized - passes.begin()].Get();
          }
        }
        list->SetPipelineState(pipeline);
        list->Dispatch(step.groups[0], step.groups[1], step.groups[2]);
      }
    };
    run(frame.early);
    constexpr std::array<uint32_t, 2> INPUTS = {FIRST_INPUT, FIRST_INPUT + 1};
    change(INPUTS, WRITTEN, READ);
    run(frame.late);
    change(INPUTS, READ, WRITTEN);
    // What the picks read; the votes stay writable, ClearFeedbackHistory's writes done first [NV: LightsBaker.cpp:1561-1566].
    std::vector<uint32_t> read_by_picks;
    for (uint32_t index = 0; index < FIRST_INPUT; ++index) {
      if (std::ranges::find(READ_BY_PICKS, resources_[index].about.slot) != READ_BY_PICKS.end()) read_by_picks.push_back(index);
    }
    change(read_by_picks, WRITTEN, READ);
    list->ResourceBarrier(1, &uav_barrier);
    state.LateRan();
  }

 private:
  struct Pipeline {
    std::string_view entry;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> state;
  };
  struct Resource {
    NeeatResource about;
    Microsoft::WRL::ComPtr<ID3D12Resource> resource;
  };
  // NeeatResources' order: u0 to u9 at their own numbers, then the rest; the last two are the late passes' inputs.
  static constexpr uint32_t FIRST_INPUT = 19;
  // rt_neeat.hlsli's t0 to t6 of space 2 as NVIDIA's u registers.
  static constexpr std::array<uint32_t, PICK_READ_VIEWS - 1> READ_BY_PICKS = {0, 1, 2, 8, 9, 18, 19};
  static constexpr uint32_t VOTE_WEIGHT = 11;
  static constexpr uint32_t VOTE_LIGHT = 12;

  Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
  std::vector<Pipeline> pipelines_;
  std::array<SizedPipelines, NEEAT_LIST_SIZES.size() - 1> sized_pipelines_;
  std::vector<Resource> resources_;
  uint32_t width_ = 0;
  uint32_t height_ = 0;
  uint32_t list_size_ = 0;
  uint32_t light_room_ = MAX_LISTED_TORCHES;
};

}  // namespace twattila::dlaa_helper

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NEEAT_D3D12_HPP_
