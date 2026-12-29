/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The placing and the top level's build in one scratch buffer (rt_place_scratch.hpp), on the card: frames of random draws, each list a
// placing, the barrier of rt_d3d12.hpp and the build of the instances it placed. No bar proves that barrier: a list without it
// is not for the card, and here as in the helper one on everything stands behind each of the placing's dispatches already. The helper's step log
// (tw_cluster_places <log> --spoil) shows only that the wait is told between the two users.
// What a structure is worth is what rays find in it (top_rays.cs_6_5.hlsl): D3D12 promises the same intersections in the same order from two builds
// of the same instances, and says that their bytes may differ (DirectX-Specs Raytracing.md:2060-2072).
#pragma once

#include <format>
#include <functional>
#include <random>
#include <string>

#include "test/tw_kept_casters/place_card.hpp"

namespace place_card {

// What one ray found (top_rays.cs_6_5.hlsl): its nearest hit, then all its hits.
struct RayFinds {
  std::array<uint32_t, 4> nearest = {};  // the instance's index (all ones: none; its top bit turned: another group was met), then the bits of its distance and barycentrics
  uint32_t hits = 0;
  uint32_t together = 0;  // a hash of the hits, whatever their order
  uint32_t in_turn = 0;   // the same in the order in which they came
  uint32_t own = 0;       // a ray aimed at an instance found it where the list has it
  [[nodiscard]] bool SameHits(const RayFinds& other) const { return nearest == other.nearest && hits == other.hits && together == other.together; }
};
static_assert(sizeof(RayFinds) == 32);

class ScratchCard : public Card {
 public:
  static constexpr uint64_t BEHIND = 65536;  // bytes of the buffer behind the scratch, which nothing may touch
  static constexpr uint32_t COMB_RAYS = 4096;  // top_rays.cs_6_5.hlsl

  explicit ScratchCard(std::span<const BYTE> top_rays) {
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
        .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION,  // each hit told once (Raytracing.md:4303)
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

    changed_ = Upload(uint64_t{CAPACITY} * sizeof(Desc), &changed_data_);
    found_ = Buffer(((uint64_t{CAPACITY} * 3) + (uint64_t{COMB_RAYS} * 2)) * sizeof(RayFinds));
    std::array<D3D12_ROOT_PARAMETER, 4> parameters = {};
    parameters[0] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 0}};
    parameters[1] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 1}};
    parameters[2] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 0}};
    parameters[3] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.ShaderRegister = 0, .Num32BitValues = 2}};
    const D3D12_ROOT_SIGNATURE_DESC roots = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> error;
    Need(D3D12SerializeRootSignature(&roots, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error), "the rays' root signature");
    Need(device_->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&ray_roots_)), "the rays' root signature");
    const D3D12_COMPUTE_PIPELINE_STATE_DESC rays = {.pRootSignature = ray_roots_.Get(), .CS = {.pShaderBytecode = top_rays.data(), .BytecodeLength = top_rays.size()}};
    Need(device_->CreateComputePipelineState(&rays, IID_PPV_ARGS(&ray_kernel_)), "the rays' pipeline");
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

  // What rays find in the top level as it stands, aimed at the last frame's list; `exchanged`: top_rays.cs_6_5.hlsl's planted fault.
  [[nodiscard]] std::vector<RayFinds> Finds(bool exchanged = false) {
    const auto instances = static_cast<uint32_t>(Scene().size());
    const uint32_t rays = (instances * 3) + (COMB_RAYS * 2);
    Begin();
    const D3D12_RESOURCE_BARRIER built = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV, .UAV = {.pResource = top_.Get()}};
    list_->ResourceBarrier(1, &built);
    list_->SetComputeRootSignature(ray_roots_.Get());
    list_->SetPipelineState(ray_kernel_.Get());
    list_->SetComputeRootShaderResourceView(0, top_->GetGPUVirtualAddress());
    list_->SetComputeRootShaderResourceView(1, descs_[last_]->GetGPUVirtualAddress());
    list_->SetComputeRootUnorderedAccessView(2, found_->GetGPUVirtualAddress());
    const std::array<uint32_t, 2> constants = {instances, exchanged ? 1u : 0u};
    list_->SetComputeRoot32BitConstants(3, static_cast<UINT>(constants.size()), constants.data(), 0);
    list_->Dispatch((rays + 63) / 64, 1, 1);
    End();
    const std::vector<uint8_t> bytes = Read(found_.Get(), uint64_t{rays} * sizeof(RayFinds));
    std::vector<RayFinds> finds(rays);
    std::memcpy(finds.data(), bytes.data(), bytes.size());
    return finds;
  }

  // The last frame's whole list, `change` made to its copy on the processor, built in the scratch of its own: what the rays aimed at the unchanged
  // list find then. The wrong structure is a whole, legal one: nothing here asks the card for something undefined.
  [[nodiscard]] std::vector<RayFinds> FindsAfter(const std::function<void(std::span<Desc>)>& change) {
    const std::vector<uint8_t> bytes = Read(descs_[last_].Get(), uint64_t{CAPACITY} * sizeof(Desc));
    std::vector<Desc> descs(CAPACITY);
    std::memcpy(descs.data(), bytes.data(), bytes.size());
    change(descs);
    std::memcpy(changed_data_, descs.data(), bytes.size());
    Begin();
    BuildFrom(changed_.Get(), apart_.Get());
    End();
    return Finds();
  }

#if defined(KEPT_DEBUG_LAYER)
  // The debug layer's errors, each printed, and the messages it threw away for want of room (it keeps 1,024): any of those could be one.
  [[nodiscard]] size_t LayerErrors() const {
    ComPtr<ID3D12InfoQueue> messages;
    Need(device_.As(&messages), "the debug layer's messages");
    size_t errors = 0;
    for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index) {
      SIZE_T bytes = 0;
      Need(messages->GetMessage(index, nullptr, &bytes), "a message's size");
      std::vector<uint8_t> room(bytes);
      auto* message = reinterpret_cast<D3D12_MESSAGE*>(room.data());
      Need(messages->GetMessage(index, message, &bytes), "a message");
      if (message->Severity > D3D12_MESSAGE_SEVERITY_ERROR) continue;
      std::printf("D3D12: %s\n", message->pDescription);
      ++errors;
    }
    const UINT64 thrown_away = messages->GetNumMessagesDiscardedByMessageCountLimit();
    if (thrown_away != 0) std::printf("D3D12: %llu messages thrown away\n", thrown_away);
    return errors + static_cast<size_t>(thrown_away);
  }
#endif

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
  ComPtr<ID3D12Resource> changed_;
  ComPtr<ID3D12Resource> found_;
  ComPtr<ID3D12RootSignature> ray_roots_;
  ComPtr<ID3D12PipelineState> ray_kernel_;
  uint8_t* changed_data_ = nullptr;
  std::vector<uint32_t> noise_;
  uint64_t scratch_bytes_ = 0;
};

// Rays that found something else, by their hits or, `in_turn`, by the hits' order alone; one list longer than the other: all of them.
inline size_t RaysApart(const std::vector<RayFinds>& a, const std::vector<RayFinds>& b, bool in_turn) {
  if (a.size() != b.size()) return std::max(a.size(), b.size());
  size_t count = 0;
  for (size_t ray = 0; ray < a.size(); ++ray) count += (in_turn ? a[ray].in_turn == b[ray].in_turn : a[ray].SameHits(b[ray])) ? 0 : 1;
  return count;
}

struct ScratchRun {
  std::vector<std::vector<Desc>> scenes;
  std::vector<std::vector<uint8_t>> tops;
  std::vector<std::vector<RayFinds>> finds;
  [[nodiscard]] size_t RaysAgainst(const ScratchRun& other, bool in_turn) const {
    if (finds.size() != other.finds.size()) return SIZE_MAX;
    size_t count = 0;
    for (size_t frame = 0; frame < finds.size(); ++frame) count += RaysApart(finds[frame], other.finds[frame], in_turn);
    return count;
  }
  // What the list itself says of every frame, whatever another structure holds: each ray aimed at an instance found it, and the comb met at least
  // as many triangles as stand there.
  [[nodiscard]] bool FindsItsList() const {
    for (size_t frame = 0; frame < scenes.size(); ++frame) {
      const size_t aimed = scenes[frame].size() * 3;
      if (frame >= finds.size() || finds[frame].size() != aimed + (size_t{ScratchCard::COMB_RAYS} * 2)) return false;
      const std::span<const RayFinds> rays(finds[frame]);
      if (!std::ranges::all_of(rays.first(aimed), [](const RayFinds& ray) { return ray.own == 1; })) return false;
      size_t met = 0;
      for (const RayFinds& ray : rays.subspan(aimed)) met += ray.hits;
      if (met < scenes[frame].size()) return false;
    }
    return !scenes.empty();
  }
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
    card->Frame(kernel, frame, draws, &view, 5000, 0, {}, 0.f, (top == ScratchTop::NONE) ? std::function<void()>() : [&] { card->BuildTop(top == ScratchTop::APART); });
    run.scenes.push_back(card->Scene());
    if (top != ScratchTop::NONE) {
      run.tops.push_back(card->Top());
      run.finds.push_back(card->Finds());
    }
  }
  return run;
}

}  // namespace place_card
