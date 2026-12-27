/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The placing and the top level's build in one scratch buffer (rt_place_scratch.hpp), on the card: frames of random draws, each list a
// placing, the barrier of rt_d3d12.hpp and the build of the instances it placed. No bar proves that barrier: a list without it
// is not for the card, and here as in the helper one on everything stands behind each of the placing's dispatches already. The helper's step log
// (tw_cluster_places <log> --spoil) shows only that the wait is told between the two users.
#pragma once

#include <format>
#include <random>
#include <string>

#include "test/tw_kept_casters/place_card.hpp"

namespace place_card {

class ScratchCard : public Card {
 public:
  static constexpr uint64_t BEHIND = 65536;  // bytes of the buffer behind the scratch, which nothing may touch

  ScratchCard() {
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 options = {};
    Need(device_->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options, sizeof(options)), "ray tracing's level");
    Need(options.RaytracingTier >= D3D12_RAYTRACING_TIER_1_0 ? S_OK : E_NOTIMPL, "ray tracing");
    Need(device_.As(&ray_device_), "ray tracing's device");
    Need(list_.As(&ray_list_), "ray tracing's list");
    // One triangle, every mesh's structure.
    uint8_t* corners = nullptr;
    triangle_ = Upload(36, &corners);
    constexpr std::array<float, 9> TRIANGLE = {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f};
    std::memcpy(corners, TRIANGLE.data(), sizeof(TRIANGLE));
    const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {
        .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
        .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = 3, .VertexBuffer = {.StartAddress = triangle_->GetGPUVirtualAddress(), .StrideInBytes = 12}}};
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = {.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL,
                                                                         .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &geometry};
    const auto info = Answer(inputs);
    mesh_structure_ = Structure(info.ResultDataMaxSizeInBytes);
    const ComPtr<ID3D12Resource> mesh_scratch = Buffer(info.ScratchDataSizeInBytes);
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {
        .DestAccelerationStructureData = mesh_structure_->GetGPUVirtualAddress(), .Inputs = inputs, .ScratchAccelerationStructureData = mesh_scratch->GetGPUVirtualAddress()};
    Begin();
    ray_list_->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
    End();
    blas_ = mesh_structure_->GetGPUVirtualAddress();

    const auto top = Answer(TopInputs(CAPACITY, 0));
    top_ = Structure(top.ResultDataMaxSizeInBytes);
    scratch_bytes_ = twattila::dlaa_helper::TopScratchBytes(top.ScratchDataSizeInBytes, CAPACITY);
    scratch_ = Buffer(scratch_bytes_ + BEHIND);
    apart_ = Buffer(top.ScratchDataSizeInBytes);
    noise_.resize((scratch_bytes_ + BEHIND) / 4);
    std::mt19937 numbers(3614);
    for (uint32_t& word : noise_) word = numbers();
    uint8_t* mapped = nullptr;
    noise_upload_ = Upload(noise_.size() * 4, &mapped);
    std::memcpy(mapped, noise_.data(), noise_.size() * 4);
    size_ = Buffer(256);
    // The structure's copy: its own size at most twice over, with an address an instance.
    copy_ = Buffer((top.ResultDataMaxSizeInBytes * 2) + (uint64_t{CAPACITY} * 8) + 4096);
    readback_ = Resource(D3D12_HEAP_TYPE_READBACK, std::max(copy_->GetDesc().Width, scratch_->GetDesc().Width), D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
  }

  // The driver's scratch for the top level of `instances`, the larger of the helper's two flags.
  [[nodiscard]] uint64_t DriversAnswer(uint32_t instances) const {
    return std::max(Answer(TopInputs(instances, 0, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD)).ScratchDataSizeInBytes,
                    Answer(TopInputs(instances, 0)).ScratchDataSizeInBytes);
  }

  // Noise over the scratch and what is behind it: neither user may read what it finds there.
  void Soil() {
    Begin();
    list_->CopyBufferRegion(scratch_.Get(), 0, noise_upload_.Get(), 0, noise_.size() * 4);
    End();
  }

  // Whether the noise from `first` on still stands.
  [[nodiscard]] bool StandsFrom(uint64_t first) {
    const std::vector<uint8_t> bytes = Read(scratch_.Get(), noise_.size() * 4);
    first = (first + 3) / 4 * 4;
    return std::memcmp(bytes.data() + first, reinterpret_cast<const uint8_t*>(noise_.data()) + first, bytes.size() - first) == 0;
  }

  // Behind a placing, in its list: the top level of what it placed; `apart`: in a scratch of its own, as before they shared one.
  void BuildTop(bool apart) {
    ID3D12Resource* written = descs_[1 - last_].Get();
    const std::array<D3D12_RESOURCE_BARRIER, 2> to_build = {{
        {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
         .Transition = {.pResource = written, .StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS, .StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE}},
        {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV, .UAV = {.pResource = scratch_.Get()}},
    }};
    list_->ResourceBarrier(static_cast<UINT>(to_build.size()), to_build.data());
    BuildFrom(written, (apart ? apart_ : scratch_).Get());
  }

  // The last frame's instances built twice more: one list, one place, one scratch, the same noise in it before each. How many bytes of the two
  // differ is the driver's own doing: D3D12 promises the same behaviour of two such structures, not the same bytes (DirectX-Specs Raytracing.md:2064-2066).
  [[nodiscard]] size_t BytesOfTheDriver() {
    std::array<std::vector<uint8_t>, 2> tops;
    for (std::vector<uint8_t>& top : tops) {
      Begin();
      list_->CopyBufferRegion(apart_.Get(), 0, noise_upload_.Get(), 0, apart_->GetDesc().Width);
      const D3D12_RESOURCE_BARRIER to_build = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                               .Transition = {.pResource = apart_.Get(), .StateBefore = D3D12_RESOURCE_STATE_COPY_DEST, .StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS}};
      list_->ResourceBarrier(1, &to_build);
      BuildFrom(descs_[last_].Get(), apart_.Get());
      End();
      top = Top();
    }
    return Differing(tops[0], tops[1]);
  }
  [[nodiscard]] static size_t Differing(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    size_t count = std::max(a.size(), b.size()) - std::min(a.size(), b.size());
    for (size_t at = 0; at < std::min(a.size(), b.size()); ++at) count += (a[at] != b[at]) ? 1 : 0;
    return count;
  }

  // The top level's bytes, as D3D12 writes a structure out.
  [[nodiscard]] std::vector<uint8_t> Top() {
    Begin();
    const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC asked = {.DestBuffer = size_->GetGPUVirtualAddress(),
                                                                               .InfoType = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_SERIALIZATION};
    const D3D12_GPU_VIRTUAL_ADDRESS source = top_->GetGPUVirtualAddress();
    const D3D12_RESOURCE_BARRIER to_ask = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                           .Transition = {.pResource = size_.Get(), .StateBefore = D3D12_RESOURCE_STATE_COMMON, .StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS}};
    list_->ResourceBarrier(1, &to_ask);
    ray_list_->EmitRaytracingAccelerationStructurePostbuildInfo(&asked, 1, &source);
    End();
    uint64_t bytes = 0;
    std::memcpy(&bytes, Read(size_.Get(), 8).data(), 8);
    Need((bytes != 0 && bytes <= copy_->GetDesc().Width) ? S_OK : E_BOUNDS, "the structure's written size");
    Begin();
    const D3D12_RESOURCE_BARRIER to_write = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                             .Transition = {.pResource = copy_.Get(), .StateBefore = D3D12_RESOURCE_STATE_COMMON, .StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS}};
    list_->ResourceBarrier(1, &to_write);
    ray_list_->CopyRaytracingAccelerationStructure(copy_->GetGPUVirtualAddress(), source, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_SERIALIZE);
    End();
    return Read(copy_.Get(), bytes);
  }

 private:
  void BuildFrom(ID3D12Resource* instances, ID3D12Resource* scratch) {
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {
        .DestAccelerationStructureData = top_->GetGPUVirtualAddress(),
        .Inputs = TopInputs(CAPACITY, instances->GetGPUVirtualAddress()),
        .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
    ray_list_->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
  }
  [[nodiscard]] D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO Answer(const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs) const {
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
    ray_device_->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
    return info;
  }
  [[nodiscard]] static D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS TopInputs(
      uint32_t instances, D3D12_GPU_VIRTUAL_ADDRESS descs,
      D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE) {
    return {.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .Flags = flags, .NumDescs = instances, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .InstanceDescs = descs};
  }
  [[nodiscard]] ComPtr<ID3D12Resource> Structure(uint64_t bytes) const {
    return Resource(D3D12_HEAP_TYPE_DEFAULT, bytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
  }

  ComPtr<ID3D12Device5> ray_device_;
  ComPtr<ID3D12GraphicsCommandList4> ray_list_;
  ComPtr<ID3D12Resource> triangle_;
  ComPtr<ID3D12Resource> mesh_structure_;
  ComPtr<ID3D12Resource> top_;
  ComPtr<ID3D12Resource> apart_;
  ComPtr<ID3D12Resource> noise_upload_;
  ComPtr<ID3D12Resource> size_;
  ComPtr<ID3D12Resource> copy_;
  std::vector<uint32_t> noise_;
  uint64_t scratch_bytes_ = 0;
};

struct ScratchRun {
  std::vector<std::vector<Desc>> scenes;
  std::vector<std::vector<uint8_t>> tops;
  [[nodiscard]] bool SameScenes(const ScratchRun& other) const {
    return std::ranges::equal(scenes, other.scenes, [](const std::vector<Desc>& a, const std::vector<Desc>& b) {
      return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(Desc)) == 0;
    });
  }
  bool operator==(const ScratchRun& other) const { return tops == other.tops && SameScenes(other); }
  [[nodiscard]] size_t Instances() const {
    size_t sum = 0;
    for (const auto& scene : scenes) sum += scene.size();
    return sum;
  }
  // How many bytes of each frame's top level differ from the other run's.
  [[nodiscard]] std::string TopsAgainst(const ScratchRun& other) const {
    std::string counts;
    for (size_t frame = 0; frame < tops.size(); ++frame) counts += std::format("{}{}", counts.empty() ? "" : " ", ScratchCard::Differing(tops[frame], other.tops[frame]));
    return counts;
  }
};

// Twelve frames of 60 meshes, the same draws in every run. No top: the placing alone, in a clean scratch or a soiled one.
enum class ScratchTop { NONE,
                        APART,
                        SHARED };
inline ScratchRun RunScratch(ScratchCard* card, ID3D12PipelineState* boxes_kernel, ID3D12PipelineState* kernel, bool soiled, ScratchTop top) {
  std::mt19937 numbers(5);
  const auto between = [&](double low, double high) { return low + ((high - low) * (static_cast<double>(numbers()) / 4294967295.0)); };
  std::vector<Mesh> meshes(60);
  std::vector<std::vector<std::array<float, 4>>> corners;
  std::vector<std::vector<Rows>> places(meshes.size());
  for (size_t index = 0; index < meshes.size(); ++index) {
    meshes[index].record = static_cast<uint32_t>(index + 1);
    meshes[index].box = {.low = {-3.f, 0.f, -4.f}, .high = {3.f, 6.f, 4.f}};
    for (int count = 0; count < 200; ++count) places[index].push_back(Place(between(-900.0, 900.0), 0.0, between(-900.0, 900.0), between(-3.0, 3.0)));
    meshes[index].build = places[index][0];
    corners.push_back(Captured(Corners(meshes[index].box), meshes[index].build));
  }
  card->Clear();
  card->Build(meshes, corners, boxes_kernel);
  ScratchRun run;
  for (uint32_t frame = 1000; frame < 1012; ++frame) {
    const View view = MakeView({0.0, 2.0, 0.0}, (frame - 1000) * 0.5, 0.0, 0.4, 16.0 / 9.0, 1.0, 5000.0);
    std::vector<Draw> draws;
    for (size_t index = 0; index < meshes.size(); ++index) {
      if (numbers() % 3 == 0) continue;
      Draw draw = {.mesh = &meshes[index], .bits = DRAWN};
      for (const Rows& place : places[index]) {
        if (numbers() % 2 == 0) draw.places.push_back(place);
      }
      draws.push_back(std::move(draw));
    }
    if (soiled) card->Soil();
    card->Frame(kernel, frame, draws, &view, 5000, 0, {}, (top == ScratchTop::NONE) ? std::function<void()>() : [&] { card->BuildTop(top == ScratchTop::APART); });
    run.scenes.push_back(card->Scene());
    if (top != ScratchTop::NONE) run.tops.push_back(card->Top());
  }
  return run;
}

}  // namespace place_card
