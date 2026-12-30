/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The see-through layers' own ray scene (R-3373): this frame's blended leaves and grass as the game drew them, made anew for each late request of
// RT_LATE_SEE_THROUGH and read by that one alone [NV: dxvk-remix rtx_accel_manager.cpp and NVIDIA-RTX/godot 49a825d render_raytracing.cpp build what
// moves each frame from that frame's draws]. The add-on streams the corners and their values (dlaa_bridge.h rt_layer_corners, rt_layer_values)
// [OURS: NVIDIA has no form for a D3D11 game that draws first and traces after; from the copy here on it is hers]; rt_d3d12.hpp Late runs the
// passes between Copy and Build.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../dlaa_bridge.h"
#include "../rt_material_forms.h"
#include "./nrd_d3d12.hpp"  // SigmaFault
#include "./rt_compact_draws.h"
#include "./rt_corner_places.h"
#include "./rt_hit_material_data.hpp"

namespace twattila::dlaa_helper {

class LayerScene {
 public:
  template <typename T>
  using ComPtr = Microsoft::WRL::ComPtr<T>;

  static constexpr uint32_t PIECE = CORNER_LAYERS_PIECE;  // the corners' among the scene's pieces (rt_corner_places.h: no trace has it)
  static constexpr uint32_t FRAMES_UNUSED = 600;
  static constexpr size_t GROUPS = 3;  // a BLAS for each way to show a triangle's sides: the instance says it (RT_LAYER_*)
  using TableEntry = std::array<uint32_t, 12>;  // rt_scene_data.cs_6_5.hlsl capture_table
  // An upload: HitMaterialData's, then the pass's table, then the instances.
  static constexpr uint64_t TABLE_OFFSET = (HitMaterialData::UPLOAD_BYTES + 255) / 256 * 256;
  static constexpr uint64_t INSTANCES_OFFSET = TABLE_OFFSET + (uint64_t{dlaa_bridge::RT_LAYER_DRAWS} * sizeof(TableEntry));
  static constexpr uint64_t UPLOAD_BYTES = INSTANCES_OFFSET + (GROUPS * sizeof(D3D12_RAYTRACING_INSTANCE_DESC));
  static constexpr uint64_t CORNERS_BYTES = uint64_t{dlaa_bridge::RT_LAYER_CORNERS} * 16;

  // A request's scene, once all of it is known to fit.
  struct Plan {
    std::vector<uint32_t> order;  // the draws by their group: the place here is the record's behind the first
    std::array<uint32_t, GROUPS> group_first = {};
    std::array<uint32_t, GROUPS> group_draws = {};
    std::array<uint64_t, GROUPS> blas_bytes = {};
    std::array<uint64_t, GROUPS> blas_scratch = {};
    uint64_t tlas_bytes = 0;
    uint64_t scratch_bytes = 0;  // all of them side by side: they are built at once
    uint64_t new_bytes = 0;      // of video memory
  };

  [[nodiscard]] ID3D12Resource* Corners() const { return corners_.Get(); }
  [[nodiscard]] ID3D12Resource* Values() const { return shared_[1].Get(); }
  [[nodiscard]] ID3D12Resource* Top() const { return tlas_.Get(); }
  [[nodiscard]] ID3D12Resource* LeftOut() const { return left_out_.Get(); }
  [[nodiscard]] const HitMaterialData::Upload& UploadOf(size_t slot) const { return uploads_[slot]; }
  [[nodiscard]] bool Holds() const { return corners_ != nullptr || shared_[0] != nullptr; }
  [[nodiscard]] uint32_t UsedFrame() const { return used_frame_; }

  // The add-on's two by their legacy handles, as HitMaterialData::OpenShared. `*changed`: Values() is another one. False: they would not open.
  template <typename Wait>
  bool Open(ID3D12Device* device, const dlaa_bridge::Shared& shared, const Wait& wait, bool* changed) {
    used_frame_ = shared.rt_frame;
    if (generation_ == shared.rt_layer_generation) return shared_[0] != nullptr;
    if (!wait()) return false;
    shared_ = {};
    generation_ = shared.rt_layer_generation;
    *changed = true;
    const std::array<uint64_t, 2> handles = {shared.rt_layer_corners, shared.rt_layer_values};
    constexpr std::array<uint64_t, 2> BYTES = {CORNERS_BYTES, uint64_t{dlaa_bridge::RT_LAYER_CORNERS} * dlaa_bridge::RT_VERTEX_VALUE_BYTES};
    for (size_t index = 0; index < handles.size(); ++index) {
      if (FAILED(device->OpenSharedHandle(reinterpret_cast<HANDLE>(static_cast<uintptr_t>(handles[index])), IID_PPV_ARGS(shared_[index].GetAddressOf())))
          || shared_[index]->GetDesc().Width < BYTES[index]) {
        shared_ = {};
        return false;
      }
    }
    return true;
  }

  // Whether every number of the request lies in its room, and what its scene takes. A text: why not; nothing was made or recorded.
  std::string Fit(ID3D12Device5* device, const dlaa_bridge::Shared& shared, const MaterialTables& tables, uint32_t entries_left,
                  D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS build_flags, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS top_flags, Plan* plan) {
    const uint32_t draws = shared.rt_layer_draw_count;
    const uint32_t materials = std::min(shared.rt_material_count, dlaa_bridge::RT_MATERIALS);
    if (draws == 0 || draws > dlaa_bridge::RT_LAYER_DRAWS || tables.surfaces.size() != draws || tables.materials == nullptr
        || shared.rt_layer_corner_count > dlaa_bridge::RT_LAYER_CORNERS) {
      return std::format("{} draws with {} surfaces, {} corners", draws, tables.surfaces.size(), shared.rt_layer_corner_count);
    }
    constexpr uint32_t REGISTERS = (dlaa_bridge::RT_LAYER_CONSTANTS_FIRST + (dlaa_bridge::RT_LAYER_DRAWS * dlaa_bridge::RT_SURFACE_CONSTANT_BYTES)) / 16;
    uint64_t instances = 0;
    for (uint32_t index = 0; index < draws; ++index) {
      const dlaa_bridge::RtLayerDraw& draw = shared.rt_layer_draws[index];
      const dlaa_bridge::RtSurface& surface = tables.surfaces[index];
      const bool corners_fit = draw.corners != 0 && draw.corners <= shared.rt_layer_corner_count && draw.first_corner <= shared.rt_layer_corner_count - draw.corners
                               && draw.corners % 3 == 0 && surface.first_value == draw.first_corner && surface.instance_corners != 0 && surface.instance_corners % 3 == 0
                               && draw.corners % surface.instance_corners == 0;
      const uint32_t draw_instances = corners_fit ? draw.corners / surface.instance_corners : 0u;
      instances += draw_instances;
      if (!corners_fit || draw.flags >= GROUPS || draw_instances > dlaa_bridge::RT_INSTANCE_VALUES
          || draw.first_instance > dlaa_bridge::RT_INSTANCE_VALUES - draw_instances || surface.material >= materials
          || (tables.materials[surface.material].form & MATERIAL_KIND) == MATERIAL_KIND_BLEND || surface.registers > REGISTERS
          || surface.constants_first > REGISTERS - surface.registers || surface.places_row >= tables.places.size()) {
        return std::format("draw {} of {}: {} corners from {} of {}, an instance {}, instances from {}, flags {}, material {} of {}, {} registers from {}, row {} of {}", index, draws,
                           draw.corners, draw.first_corner, shared.rt_layer_corner_count, surface.instance_corners, draw.first_instance, draw.flags, surface.material, materials,
                           surface.registers, surface.constants_first, surface.places_row, tables.places.size());
      }
    }
    if (instances > entries_left) return std::format("{} instances, {} entries left", instances, entries_left);

    *plan = {.order = std::vector<uint32_t>(draws)};
    for (uint32_t index = 0; index < draws; ++index) {
      plan->order[index] = index;
      ++plan->group_draws[shared.rt_layer_draws[index].flags];
    }
    std::ranges::stable_sort(plan->order, {}, [&](uint32_t index) { return shared.rt_layer_draws[index].flags; });
    for (size_t group = 1; group < GROUPS; ++group) plan->group_first[group] = plan->group_first[group - 1] + plan->group_draws[group - 1];

    Describe(shared, *plan, 0);
    for (size_t group = 0; group < GROUPS; ++group) {
      if (plan->group_draws[group] == 0) continue;
      const auto inputs = GroupInputs(*plan, group, build_flags);
      D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
      device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
      if (info.ResultDataMaxSizeInBytes == 0) return "the driver has no size for its triangles";
      plan->blas_bytes[group] = info.ResultDataMaxSizeInBytes;
      plan->blas_scratch[group] = plan->scratch_bytes;
      plan->scratch_bytes += Aligned(info.ScratchDataSizeInBytes);
      if (info.ResultDataMaxSizeInBytes > Width(blas_[group])) plan->new_bytes += Grown(info.ResultDataMaxSizeInBytes);
    }
    const auto top = TopInputs(GROUPS, 0, top_flags);
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
    device->GetRaytracingAccelerationStructurePrebuildInfo(&top, &info);
    if (info.ResultDataMaxSizeInBytes == 0) return "the driver has no size for its instances";
    plan->tlas_bytes = info.ResultDataMaxSizeInBytes;
    plan->scratch_bytes = std::max(plan->scratch_bytes, Aligned(info.ScratchDataSizeInBytes));  // the TLAS behind them, in the same place
    if (plan->scratch_bytes > Width(scratch_)) plan->new_bytes += Grown(plan->scratch_bytes);
    if (tlas_ == nullptr) plan->new_bytes += plan->tlas_bytes;
    if (corners_ == nullptr) plan->new_bytes += CORNERS_BYTES;
    return {};
  }

  // What the plan lacks, each by `buffer` (RtScene12::Buffer); the smaller ones before go to `release`. False: no memory; what was made stays.
  template <typename MakeBuffer, typename Release>
  bool Make(const Plan& plan, size_t slot, uint64_t left_out_bytes, const MakeBuffer& buffer, const Release& release) {
    const auto on_card = [&](uint64_t bytes, D3D12_RESOURCE_STATES state) {
      return buffer(bytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, state);
    };
    const auto grow = [&](ComPtr<ID3D12Resource>* place, uint64_t bytes, D3D12_RESOURCE_STATES state) {
      if (bytes <= Width(*place)) return true;
      ComPtr<ID3D12Resource> made = on_card(Grown(bytes), state);
      if (!made) return false;
      if (*place) release(std::move(*place));
      *place = std::move(made);
      return true;
    };
    for (size_t group = 0; group < GROUPS; ++group) {
      if (!grow(std::addressof(blas_[group]), plan.blas_bytes[group], D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE)) return false;
    }
    if (!grow(std::addressof(scratch_), plan.scratch_bytes, D3D12_RESOURCE_STATE_COMMON)) return false;
    if (!tlas_) {
      tlas_ = on_card(plan.tlas_bytes, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
    }
    if (!left_out_) {
      left_out_ = on_card(left_out_bytes, D3D12_RESOURCE_STATE_COMMON);
    }
    HitMaterialData::Upload& upload = uploads_[slot];
    if (!upload.buffer) {
      upload.buffer = buffer(UPLOAD_BYTES, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
      if (upload.buffer && FAILED(upload.buffer->Map(0, nullptr, reinterpret_cast<void**>(&upload.data)))) {
        upload = {};
      }
    }
    if (!corners_) {
      corners_ = on_card(CORNERS_BYTES, D3D12_RESOURCE_STATE_COMMON);
    }
    return tlas_ && left_out_ && upload.buffer && corners_;
  }

  // The corners as this frame drew them, into a copy: the pass empties bad triangles in place, and the shared buffer is the add-on's to write.
  void Copy(ID3D12GraphicsCommandList* list, const dlaa_bridge::Shared& shared) const {
    list->CopyBufferRegion(corners_.Get(), 0, shared_[0].Get(), 0, uint64_t{shared.rt_layer_corner_count} * 16);
    Barrier(list, corners_.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  }

  // The scene data's table: each draw a capture that is captured every frame, its record behind `first_record` by the plan's order, its instances'
  // entries from `first_entry` on, its surface from `first_surface` on in the ring. `record_word`: a leaf's and a grass blade's (rt_scene.hlsli).
  // The triangles they have.
  uint32_t WriteTable(size_t slot, const dlaa_bridge::Shared& shared, const MaterialTables& tables, const Plan& plan, uint32_t first_record, uint32_t first_entry,
                      uint32_t first_surface, std::array<uint32_t, 2> record_word) const {
    uint32_t triangles = 0;
    for (uint32_t place = 0; place < plan.order.size(); ++place) {
      const uint32_t index = plan.order[place];
      const dlaa_bridge::RtLayerDraw& draw = shared.rt_layer_draws[index];
      const dlaa_bridge::RtSurface& surface = tables.surfaces[index];
      const bool grass = (tables.materials[surface.material].form & MATERIAL_KIND) == MATERIAL_KIND_GRASS;
      const TableEntry entry = {(PIECE << CORNER_PIECE_SHIFT) + draw.first_corner, draw.corners, CORNER_STATIC_TRIANGLES, first_entry,
                                first_record + (SigmaFault(L"layer_order") ? index : place), record_word[grass ? 1 : 0], triangles,
                                dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_FOLIAGE | (grass ? dlaa_bridge::RT_GRASS : 0u),
                                0u,  // no cut-off: the layers' rays read the leaf's alpha itself
                                first_surface + index, dlaa_bridge::RT_NO_ROWS, draw.first_instance};
      std::memcpy(uploads_[slot].data + TABLE_OFFSET + (place * sizeof(entry)), entry.data(), sizeof(entry));
      triangles += draw.corners / 3;
      first_entry += draw.corners / surface.instance_corners;
    }
    return triangles;
  }
  [[nodiscard]] D3D12_GPU_VIRTUAL_ADDRESS TableAddress(size_t slot) const { return uploads_[slot].buffer->GetGPUVirtualAddress() + TABLE_OFFSET; }

  // Behind the pass: a BLAS for each group, from scratch, and the TLAS over them [NV: dxvk-remix rtx_accel_manager.cpp, dynamic BLASes: built anew,
  // PREFER_FAST_BUILD]. `eye`: the scene's places are from it where its w is set.
  void Build(ID3D12GraphicsCommandList4* list, size_t slot, const dlaa_bridge::Shared& shared, const Plan& plan, uint32_t first_record, uint8_t mask,
             const std::array<float, 4>& eye, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS build_flags,
             D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS top_flags) {
    Barrier(list, corners_.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    Describe(shared, plan, corners_->GetGPUVirtualAddress());
    constexpr std::array<UINT, GROUPS> FLAGS = {D3D12_RAYTRACING_INSTANCE_FLAG_NONE, D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE,
                                                D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_FRONT_COUNTERCLOCKWISE};
    static_assert(dlaa_bridge::RT_LAYER_BOTH_SIDES == 1 && dlaa_bridge::RT_LAYER_COUNTER_CLOCKWISE == 2);
    std::array<D3D12_RAYTRACING_INSTANCE_DESC, GROUPS> instances = {};
    UINT count = 0;
    for (size_t group = 0; group < GROUPS; ++group) {
      if (plan.group_draws[group] == 0) continue;
      const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {
          .DestAccelerationStructureData = blas_[group]->GetGPUVirtualAddress(),
          .Inputs = GroupInputs(plan, group, build_flags),
          .ScratchAccelerationStructureData = scratch_->GetGPUVirtualAddress() + plan.blas_scratch[group],
      };
      list->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
      D3D12_RAYTRACING_INSTANCE_DESC& instance = instances[count++];
      instance = {.InstanceID = first_record + plan.group_first[group], .InstanceMask = mask, .Flags = FLAGS[group],
                  .AccelerationStructure = blas_[group]->GetGPUVirtualAddress()};
      for (size_t axis = 0; axis < 3; ++axis) {
        instance.Transform[axis][axis] = 1.f;
        instance.Transform[axis][3] = (eye[3] != 0.f ? -eye[axis] : 0.f);
      }
    }
    std::memcpy(uploads_[slot].data + INSTANCES_OFFSET, instances.data(), sizeof(instances));
    const D3D12_RESOURCE_BARRIER built = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
    list->ResourceBarrier(1, &built);
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC top = {
        .DestAccelerationStructureData = tlas_->GetGPUVirtualAddress(),
        .Inputs = TopInputs(count, uploads_[slot].buffer->GetGPUVirtualAddress() + INSTANCES_OFFSET, top_flags),
        .ScratchAccelerationStructureData = scratch_->GetGPUVirtualAddress(),
    };
    list->BuildRaytracingAccelerationStructure(&top, 0, nullptr);
    list->ResourceBarrier(1, &built);
  }

  // All of it, each by `release`. The views that name them are the caller's to empty first.
  template <typename Release>
  void LetGo(const Release& release) {
    std::vector<ComPtr<ID3D12Resource>*> all = {std::addressof(corners_), std::addressof(tlas_), std::addressof(scratch_), std::addressof(left_out_)};
    for (auto& resource : blas_) all.push_back(std::addressof(resource));
    for (auto& resource : shared_) all.push_back(std::addressof(resource));
    for (auto& upload : uploads_) all.push_back(std::addressof(upload.buffer));
    for (ComPtr<ID3D12Resource>* const resource : all) {
      if (*resource) release(std::move(*resource));
    }
    uploads_ = {};
    generation_.reset();
  }

 private:
  static constexpr uint64_t Aligned(uint64_t bytes) { return (bytes + 255) / 256 * 256; }
  static constexpr uint64_t Grown(uint64_t bytes) { return Aligned(bytes + (bytes / 4)); }
  static uint64_t Width(const ComPtr<ID3D12Resource>& buffer) { return buffer ? buffer->GetDesc().Width : 0; }
  static void Barrier(ID3D12GraphicsCommandList* list, ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                            .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = before, .StateAfter = after}};
    list->ResourceBarrier(1, &barrier);
  }
  // Not opaque: each hit's alpha is asked.
  void Describe(const dlaa_bridge::Shared& shared, const Plan& plan, D3D12_GPU_VIRTUAL_ADDRESS corners) {
    geometries_.clear();
    for (const uint32_t index : plan.order) {
      const dlaa_bridge::RtLayerDraw& draw = shared.rt_layer_draws[index];
      geometries_.push_back({.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
                             .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = draw.corners,
                                           .VertexBuffer = {.StartAddress = corners + (uint64_t{draw.first_corner} * 16), .StrideInBytes = 16}}});
    }
  }
  [[nodiscard]] D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS GroupInputs(const Plan& plan, size_t group,
                                                                                 D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS flags) const {
    return {.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .Flags = flags, .NumDescs = plan.group_draws[group], .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
            .pGeometryDescs = geometries_.data() + plan.group_first[group]};
  }
  static D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS TopInputs(UINT count, D3D12_GPU_VIRTUAL_ADDRESS instances,
                                                                        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS flags) {
    return {.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .Flags = flags, .NumDescs = count, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .InstanceDescs = instances};
  }

  std::array<ComPtr<ID3D12Resource>, 2> shared_;  // the add-on's: the corners, their values
  std::optional<uint32_t> generation_;            // theirs
  ComPtr<ID3D12Resource> corners_;
  ComPtr<ID3D12Resource> left_out_;  // the pass counts there; nobody reads it
  std::array<ComPtr<ID3D12Resource>, GROUPS> blas_;
  ComPtr<ID3D12Resource> tlas_;
  ComPtr<ID3D12Resource> scratch_;
  std::array<HitMaterialData::Upload, HitMaterialData::SLOTS> uploads_;
  std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geometries_;
  uint32_t used_frame_ = 0;  // the last request that asked for it
};

}  // namespace twattila::dlaa_helper
