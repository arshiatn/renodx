/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <format>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "./rt_fire_host.hpp"
#include "./rt_neeat_d3d12.hpp"

#include "rt_fire_0.h"  // dxc -Fh (build.ps1): rt_fire_lights.hlsl's FIRE_MODE 0 to 10
#include "rt_fire_1.h"
#include "rt_fire_10.h"
#include "rt_fire_2.h"
#include "rt_fire_3.h"
#include "rt_fire_4.h"
#include "rt_fire_5.h"
#include "rt_fire_6.h"
#include "rt_fire_7.h"
#include "rt_fire_8.h"
#include "rt_fire_9.h"

namespace twattila::dlaa_helper {

// The fires' buffers and passes (rt_fire_lights.hlsl) behind the torches in NEE-AT's list. Nothing is made before a battle's first lamp
// of a mesh's fire. The passes have the scene's own root signature; their views lie in its table, space 3.
class FireLights12 {
 public:
  static constexpr UINT READ_VIEWS = 2;      // t0 the meshes' boxes, t1 the torches' shares
  static constexpr UINT WRITTEN_VIEWS = 18;  // u0 to u17; u11 is the test's alone
  static constexpr UINT VIEWS = READ_VIEWS + WRITTEN_VIEWS + 1;  // and b0

  // rt_fire_lights.hlsl's cbuffer.
  struct Constants {
    uint32_t slot_count;
    uint32_t torch_count;
    uint32_t frame;
    float time;  // the helper's builds read the card's own
    uint32_t first;
    uint32_t block;
    uint32_t cluster_first;
    uint32_t cluster_block;
    uint32_t task_block;
    uint32_t past_valid;
    uint32_t past_first;
    float past_time;
    uint32_t watched;
    float watched_above;
    uint32_t place_entries;
  };

  // A frame's: what the scene and its list have.
  struct View {
    size_t slot;               // the frame's, whose last work on the card is done
    uint32_t instances;        // the scene's descs, used or not
    uint32_t place_entries;    // rt_place's table_entries
    bool past_valid;           // NEE-AT has votes for the last frame's list
    ID3D12Resource* boxes;     // rt_kept_boxes.cs_6_5.hlsl's
  };

  explicit FireLights12(size_t slots) : counts_wait_(slots) {}

  // The blocks a frame's list needs, by what the last frame of the same slot wanted, whose work is done. `*report`: lines for the log.
  FireBlocks Blocks(size_t slot, std::string* report) {
    const auto say = [report](const std::string& line) { *report += (report->empty() ? "[TW ray tracing] " : "\n[TW ray tracing] ") + line; };
    if (std::exchange(counts_wait_[slot], uint8_t{0}) != 0) {
      std::memcpy(counts_.data(), counts_data_ + (slot * COUNT_BYTES), sizeof(counts_));
      if (counts_[COUNT_LEFT_OUT] != 0 && !std::exchange(left_out_said_, true)) {
        say(std::format("fires: no room for {} burning meshes this frame, their lamps keep all of their light (wanted {} triangles).", counts_[COUNT_LEFT_OUT], counts_[COUNT_TRIANGLES_WANTED]));
      }
      if (counts_[COUNT_RUNS] != 0 && !std::exchange(said_, true)) {
        say(std::format("fires: {} meshes burn, {} of them with lamps, {} triangles and {} clusters in the light list, {} lamps share their light, {} lamps in no box, {} MB.",
                        counts_[COUNT_BURNING], counts_[COUNT_RUNS], counts_[COUNT_TRIANGLES], counts_[COUNT_CLUSTERS], counts_[COUNT_TWINS], counts_[COUNT_NO_BOX], Bytes() >> 20));
      }
      if (const auto line = burn_speed_.Take(counts_[COUNT_WATCHED_KEY], std::bit_cast<float>(counts_[COUNT_WATCHED_BURN]), std::bit_cast<float>(counts_[COUNT_WATCHED_TIME]))) {
        say(*line);
      }
    }
    return FireRoom(MAX_LISTED_TORCHES, counts_[COUNT_TRIANGLES_WANTED], counts_[COUNT_CLUSTERS_WANTED], counts_[COUNT_TASKS_WANTED]);
  }

  // `make(code, state)`: a pipeline with the scene's root signature.
  bool MakePipelines(const auto& make) {
    const std::array<std::span<const unsigned char>, MODES> codes = {RT_FIRE_0, RT_FIRE_1, RT_FIRE_2, RT_FIRE_3, RT_FIRE_4, RT_FIRE_5, RT_FIRE_6, RT_FIRE_7, RT_FIRE_8, RT_FIRE_9, RT_FIRE_10};
    for (size_t mode = 0; mode < MODES; ++mode) {
      if (!pipelines_[mode] && !make(codes[mode], std::addressof(pipelines_[mode]))) return false;
    }
    return true;
  }

  // Its buffers for `blocks`, `instances` descs and rt_place's table. `grow(buffer, bytes)`: the scene's GrowBuffer; `mapped(bytes, heap,
  // data)`: a buffer of the processor's side. False: no memory for one of them; the next frame asks again.
  bool MakeBuffers(ID3D12Device* device, const FireBlocks& blocks, uint32_t instances, uint32_t place_entries, const auto& grow, const auto& mapped) {
    if (!arguments_) {
      const D3D12_INDIRECT_ARGUMENT_DESC dispatch = {.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH};
      const D3D12_COMMAND_SIGNATURE_DESC desc = {.ByteStride = sizeof(D3D12_DISPATCH_ARGUMENTS), .NumArgumentDescs = 1, .pArgumentDescs = &dispatch};
      if (FAILED(device->CreateCommandSignature(&desc, nullptr, IID_PPV_ARGS(arguments_.ReleaseAndGetAddressOf())))) return false;
    }
    if (constants_data_ == nullptr) constants_ = mapped(counts_wait_.size() * CONSTANT_BYTES, D3D12_HEAP_TYPE_UPLOAD, &constants_data_);
    if (counts_data_ == nullptr) readback_ = mapped(counts_wait_.size() * COUNT_BYTES, D3D12_HEAP_TYPE_READBACK, &counts_data_);
    if (constants_data_ == nullptr || counts_data_ == nullptr) return false;
    blocks_ = blocks;
    constexpr uint64_t WORD = sizeof(uint32_t);
    const std::array<uint64_t, OWN> bytes = {
        (uint64_t{instances} + 31) / 32 * WORD, MAX_LISTED_TORCHES / 32 * WORD, MAX_LISTED_TORCHES / 32 * WORD, uint64_t{MAX_LISTED_TORCHES} * STRIDES[SHARES],
        uint64_t{blocks.tasks} * STRIDES[4], uint64_t{blocks.tasks} * STRIDES[5], uint64_t{blocks.tasks} * WORD, 0, uint64_t{place_entries} * STRIDES[8],
        6 * WORD, COUNT_BYTES, uint64_t{instances} * WORD,
    };
    for (size_t index = 0; index < OWN; ++index) {
      if (index != MEANS && !grow(std::addressof(buffers_[index]), bytes[index])) return false;
    }
    // Two in turns: a larger block makes only this frame's anew.
    turn_ ^= 1;
    return grow(std::addressof(means_[turn_]), uint64_t{blocks.triangles} * STRIDES[MEANS]) && grow(std::addressof(means_[turn_ ^ 1]), STRIDES[MEANS]);
  }

  // A frame's views in the scene's table, behind MakeBuffers and `list`'s own: `at(index)` is the place of the view `index` of VIEWS.
  void WriteViews(ID3D12Device* device, const auto& at, const View& view, const Neeat12& list) const {
    const auto read = [&](ID3D12Resource* buffer, uint32_t stride, UINT index) {
      const D3D12_SHADER_RESOURCE_VIEW_DESC desc = {.ViewDimension = D3D12_SRV_DIMENSION_BUFFER, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                    .Buffer = {.NumElements = static_cast<UINT>(buffer->GetDesc().Width / stride), .StructureByteStride = stride}};
      device->CreateShaderResourceView(buffer, &desc, at(index));
    };
    const auto written = [&](ID3D12Resource* buffer, uint32_t stride, DXGI_FORMAT format, UINT index) {
      const D3D12_UNORDERED_ACCESS_VIEW_DESC desc = {.Format = format, .ViewDimension = D3D12_UAV_DIMENSION_BUFFER,
                                                     .Buffer = {.NumElements = static_cast<UINT>(buffer->GetDesc().Width / stride),
                                                                .StructureByteStride = (format == DXGI_FORMAT_UNKNOWN ? stride : 0)}};
      device->CreateUnorderedAccessView(buffer, nullptr, &desc, at(READ_VIEWS + index));
    };
    read(view.boxes, sizeof(float) * 4, 0);
    read(buffers_[SHARES].Get(), STRIDES[SHARES], 1);
    for (UINT index = 0; index <= COUNTS; ++index) {
      written((index == MEANS) ? means_[turn_].Get() : buffers_[index].Get(), STRIDES[index], DXGI_FORMAT_UNKNOWN, index);
    }
    written(list.ListBuffer(1), sizeof(nvidia::PolymorphicLightInfo), DXGI_FORMAT_UNKNOWN, 12);
    written(list.ListBuffer(2), sizeof(nvidia::PolymorphicLightInfoEx), DXGI_FORMAT_UNKNOWN, 13);
    written(list.ListBuffer(6), sizeof(uint32_t), DXGI_FORMAT_R32_UINT, 14);
    written(list.ListBuffer(7), sizeof(uint32_t), DXGI_FORMAT_R32_UINT, 15);
    written(buffers_[BURNING].Get(), sizeof(uint32_t), DXGI_FORMAT_UNKNOWN, 16);
    written(means_[turn_ ^ 1].Get(), STRIDES[MEANS], DXGI_FORMAT_UNKNOWN, 17);
    const D3D12_CONSTANT_BUFFER_VIEW_DESC constants = {.BufferLocation = constants_->GetGPUVirtualAddress() + (view.slot * CONSTANT_BYTES), .SizeInBytes = CONSTANT_BYTES};
    device->CreateConstantBufferView(&constants, at(READ_VIEWS + WRITTEN_VIEWS));
  }

  // Counts every trace whose list NEE-AT makes, with fires or without: a run is last frame's only if no trace lies between.
  void NextTrace() {
    if (++frame_ == 0) frame_ = 1;
  }

  // The passes, right after the torches' upload into the list and before ComputeWeights [NV: LBC:1296-1330], which is behind rt_place's
  // dispatches in the same list: they read what it wrote. The scene's root signature, its table and its root views are on the list.
  // `entries_written(begin)`: turns the hits' entries round for a pass that writes them. Leaves the shares readable.
  void Record(ID3D12GraphicsCommandList* list, const View& view, uint32_t torches, const auto& entries_written) {
    const Constants constants = {.slot_count = view.instances, .torch_count = torches, .frame = frame_, .first = torches, .block = blocks_.triangles,
                                 .cluster_first = torches + blocks_.triangles, .cluster_block = blocks_.clusters, .task_block = blocks_.tasks,
                                 .past_valid = view.past_valid ? 1u : 0u, .past_first = past_first_, .watched = burn_speed_.Watched(), .watched_above = burn_speed_.WatchedAbove(),
                                 .place_entries = view.place_entries};
    std::memcpy(constants_data_ + (view.slot * CONSTANT_BYTES), &constants, sizeof(constants));
    ID3D12Resource* const args = buffers_[ARGS].Get();
    const auto change = [list](ID3D12Resource* buffer, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
      const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                              .Transition = {.pResource = buffer, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = from, .StateAfter = to}};
      list->ResourceBarrier(1, &barrier);
    };
    constexpr D3D12_RESOURCE_STATES WRITTEN = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    const D3D12_RESOURCE_BARRIER uav_barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
    const auto run = [&](uint32_t mode, uint32_t threads) {
      list->SetPipelineState(pipelines_[mode].Get());
      list->Dispatch((threads + 63) / 64, 1, 1);
      list->ResourceBarrier(1, &uav_barrier);
    };
    const auto run_indirect = [&](uint32_t mode, uint32_t set) {
      list->SetPipelineState(pipelines_[mode].Get());
      list->ExecuteIndirect(arguments_.Get(), 1, args, set * sizeof(D3D12_DISPATCH_ARGUMENTS), nullptr, 0);
      list->ResourceBarrier(1, &uav_barrier);
    };
    list->ResourceBarrier(1, &uav_barrier);
    entries_written(true);
    run(0, std::max({view.instances, torches, COUNT_BYTES / 4}));
    entries_written(false);
    run(1, view.instances);
    run(2, torches);
    run(3, 1);
    change(args, WRITTEN, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
    run_indirect(4, 0);
    run_indirect(5, 1);
    run(6, torches);
    run_indirect(7, 1);
    run_indirect(8, 0);
    run(9, blocks_.triangles + blocks_.clusters);
    entries_written(true);
    run_indirect(10, 1);
    entries_written(false);
    change(args, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT, WRITTEN);
    ID3D12Resource* const counts = buffers_[COUNTS].Get();
    change(counts, WRITTEN, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(readback_.Get(), view.slot * COUNT_BYTES, counts, 0, COUNT_BYTES);
    change(counts, D3D12_RESOURCE_STATE_COPY_SOURCE, WRITTEN);
    change(buffers_[SHARES].Get(), WRITTEN, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    counts_wait_[view.slot] = 1;
    past_first_ = torches;
  }

  [[nodiscard]] uint64_t Bytes() const {
    uint64_t bytes = 0;
    for (const auto& buffer : buffers_) bytes += buffer ? buffer->GetDesc().Width : 0;
    for (const auto& buffer : means_) bytes += buffer ? buffer->GetDesc().Width : 0;
    return bytes;
  }

 private:
  static constexpr size_t MODES = 11;
  static constexpr uint32_t CONSTANT_BYTES = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;
  static constexpr uint32_t COUNT_BYTES = 64;
  // rt_fire_lights.hlsl's places in fire_counts.
  enum Count : uint8_t { COUNT_TRIANGLES_WANTED, COUNT_CLUSTERS_WANTED, COUNT_TASKS_WANTED, COUNT_LEFT_OUT, COUNT_TWINS, COUNT_RUNS, COUNT_TRIANGLES, COUNT_CLUSTERS, COUNT_BURNING,
                         COUNT_WATCHED_KEY, COUNT_WATCHED_BURN, COUNT_WATCHED_TIME, COUNT_NO_BOX };
  // The buffers of its own, by their registers u0 to u10; u16 behind them. MEANS stands in means_.
  static constexpr size_t SHARES = 3;
  static constexpr size_t MEANS = 7;
  static constexpr size_t ARGS = 9;
  static constexpr size_t COUNTS = 10;
  static constexpr size_t BURNING = 11;
  static constexpr size_t OWN = 12;
  static constexpr std::array<uint32_t, OWN> STRIDES = {4, 4, 4, 8, 36, 8, 4, 8, 16, 4, 4, 4};

  std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>, MODES> pipelines_;
  Microsoft::WRL::ComPtr<ID3D12CommandSignature> arguments_;
  std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, OWN> buffers_;
  std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, 2> means_;
  Microsoft::WRL::ComPtr<ID3D12Resource> constants_;
  Microsoft::WRL::ComPtr<ID3D12Resource> readback_;
  unsigned char* constants_data_ = nullptr;
  unsigned char* counts_data_ = nullptr;
  std::vector<uint8_t> counts_wait_;  // by slot: its last frame's counts are not taken yet
  std::array<uint32_t, COUNT_BYTES / 4> counts_ = {};
  FireBlocks blocks_ = {};
  FireBurnSpeed burn_speed_;
  uint32_t frame_ = 0;
  uint32_t past_first_ = 0;
  uint32_t turn_ = 0;  // which of means_ is this frame's
  bool left_out_said_ = false;
  bool said_ = false;
};

}  // namespace twattila::dlaa_helper
