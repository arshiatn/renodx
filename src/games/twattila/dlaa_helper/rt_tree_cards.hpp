/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Far trees in the rays (R-2584), the helper's half: a tree the add-on sent (../tree_species.h) becomes NVIDIA's three still cards
// through its box, with an opacity micromap each and a record of what stands behind every small triangle [NV: dx12_forest_ray_tracing
// 86e32b7, libs/ommlod and src/forest/forest_dx12_accel.cpp]. Made once a tree by tree_card_bake.hlsl, one tree at a time over three
// requests; after that no ray asks a shader for a far tree. NVIDIA's own C functions fill every input (ommlod/, Apache License 2.0).
#pragma once

#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <format>
#include <functional>
#include <memory>
#include <ranges>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../tree_species.h"
#include "./ommlod/ommlod.h"
#include "./ommlod/ommlod_dx12.h"

namespace twattila::dlaa_helper {

class TreeCards {
 public:
  template <typename T>
  using ComPtr = Microsoft::WRL::ComPtr<T>;

  static constexpr UINT DESCRIPTORS = 3;  // the bake's places in the caller's heap: its buffer, its records, its top level
  static constexpr uint32_t CARDS = 3;
  static constexpr uint32_t MAX_LEVEL = 5;  // of a card's shading triangles (createOmmFromAABB at the numbers below)
  static constexpr uint32_t MAX_BLOCKS = CARDS * ((1u << (2u * MAX_LEVEL)) / 32u);
  // A tree's room in the store: its blocks, then its records (both faces) at their most. Reserved for all trees, mapped where one lies.
  static constexpr uint32_t RECORDS_AT = MAX_BLOCKS * sizeof(ommlod_GpuOmmSparseBlock);
  static constexpr uint32_t TREE_ROOM = RECORDS_AT + (CARDS * (1u << (2u * MAX_LEVEL)) * 2u * sizeof(ommlod_GpuOmmSparseData));
  static constexpr uint64_t STORE_BYTES = uint64_t{TREE_ROOM} * tree_species::MAX_SPECIES;

  // A tree as the rays read it. Row 0 of the rows' buffer is their head instead (Head).
  struct Row {
    std::array<uint32_t, CARDS> first_block = {};  // of each card, in 8 B from the store's start
    uint32_t levels = 0;                           // of each card (4 bits each) | barks << 12 | bands << 16 | the fall-back material << 20
    uint32_t first_record = 0;                     // in 8 B from the store's start
    float half_diagonal = 0.f;
    std::array<uint16_t, 4> uv_a_metre = {};  // halves: bark 0 to 2, the leaves (a hit multiplies by the picture's size)
    std::array<uint16_t, 4> materials = {};   // of bark 0 to 2 and the leaves (7c)
    std::array<uint8_t, tree_species::MAX_BANDS> band_crowns = {};
    std::array<uint8_t, 10> reserved = {};
  };
  static_assert(sizeof(Row) == 64);
  static constexpr uint64_t ROWS_BYTES = uint64_t{tree_species::MAX_SPECIES + 1} * sizeof(Row);

  // A tree whose cards stand: what a hit and a placement need beside its row.
  struct Card {
    uint32_t species = 0;
    std::array<float, 3> box_low = {};
    std::array<float, 3> box_high = {};
    std::array<float, CARDS * 9> corners = {};  // in the bake's own order: the records' frame is made from them
    uint64_t bottom_level = 0;                  // `place`'s answer
    uint64_t bytes = 0;
    ComPtr<ID3D12Resource> micromaps;  // rays read it as long as the bottom level lives
  };

  struct Host {
    std::function<bool(uint32_t)> whole;                   // a picture (hit_textures.h id) has its finest mip on the card
    std::function<void(ID3D12GraphicsCommandList*)> bind;  // the pictures' table at root parameter ROOT_PICTURES
    std::function<uint64_t(uint32_t, uint64_t)> place;     // a place for a species' compacted bottom level of so many bytes; 0: none
    std::function<void(uint32_t)> unplace;                 // that place's list never ran, or its scene is over
    // The GPU is past its copy: the cards are the owner's (its corners go up in this list). False: no room for them.
    std::function<bool(ID3D12GraphicsCommandList*, Card&&)> stands;
    std::function<void(const std::string&)> say;           // a line for the log
  };
  enum RootParameter : UINT { ROOT_CONSTANTS, ROOT_PICTURES };

  TreeCards() = default;
  TreeCards(const TreeCards&) = delete;
  TreeCards& operator=(const TreeCards&) = delete;
  // The GPU is idle, the owner's members may be gone (no call to the host). The add-on sends every tree again to the next helper (or this
  // one's next device).
  ~TreeCards() {
    for (uint32_t species = 1; species <= tree_species::MAX_SPECIES; ++species) Gone(species);
    ommlod_dx12_destroyBakeContext(context_);
    if (block_ != nullptr) {
      UnmapViewOfFile(block_);
    }
    if (mapping_ != nullptr) {
      CloseHandle(mapping_);
    }
  }

  // Empty: this device can bake them; else why not [the kernel's needs: ommlod_dx12.h, WaveSize(32), 16-bit types, 64-bit addresses].
  // `micromaps`: ray tracing tier 1.2 with shader model 6.9.
  [[nodiscard]] static std::string Refusal(ID3D12Device* device, bool micromaps) {
    if (!micromaps) return "no opacity micromaps (DXR 1.2)";
    D3D12_FEATURE_DATA_D3D12_OPTIONS options = {};
    D3D12_FEATURE_DATA_D3D12_OPTIONS1 waves = {};
    D3D12_FEATURE_DATA_D3D12_OPTIONS4 halves = {};
    if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options)))
        || FAILED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS1, &waves, sizeof(waves)))
        || FAILED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS4, &halves, sizeof(halves)))) {
      return "its features are unknown";
    }
    if (options.TiledResourcesTier == D3D12_TILED_RESOURCES_TIER_NOT_SUPPORTED) return "no tiled buffers";
    if (!waves.Int64ShaderOps) return "no 64-bit numbers in shaders";
    if (!waves.WaveOps || waves.WaveLaneCountMin > 32 || waves.WaveLaneCountMax < 32) return "no waves of 32";
    if (!halves.Native16BitShaderOpsSupported) return "no 16-bit types in shaders";
    return {};
  }

  // `first_descriptor` (above 0: address 0 is NVIDIA's "none") and the DESCRIPTORS behind it are this class's. `pictures`: the ranges of
  // the pictures' table (HitTextures::RANGES).
  bool Create(ID3D12Device5* device, ID3D12CommandQueue* queue, ID3D12DescriptorHeap* heap, UINT first_descriptor, std::span<const D3D12_DESCRIPTOR_RANGE> pictures,
              std::span<const uint8_t> kernel, Host host) {
    device_ = device;
    queue_ = queue;
    heap_ = heap;
    first_descriptor_ = first_descriptor;
    host_ = std::move(host);
    const std::array<D3D12_ROOT_PARAMETER, 2> parameters = {{
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 0}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
         .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(pictures.size()), .pDescriptorRanges = pictures.data()}},
    }};
    const D3D12_STATIC_SAMPLER_DESC sampler = {.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR,
                                               .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                                               .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                                               .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
                                               .MaxLOD = D3D12_FLOAT32_MAX};
    const D3D12_ROOT_SIGNATURE_DESC root = {.NumParameters = static_cast<UINT>(parameters.size()),
                                            .pParameters = parameters.data(),
                                            .NumStaticSamplers = 1,
                                            .pStaticSamplers = &sampler,
                                            .Flags = D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED};
    ComPtr<ID3DBlob> serialized;
    if (FAILED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, serialized.GetAddressOf(), nullptr))
        || FAILED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(signature_.GetAddressOf())))) {
      return false;
    }
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {.pRootSignature = signature_.Get(), .CS = {.pShaderBytecode = kernel.data(), .BytecodeLength = kernel.size()}};
    if (FAILED(device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(pipeline_.GetAddressOf())))) return false;
    // NVIDIA's recordBake sets the pipeline and the signature itself, so everything else is bound in its callback.
    const auto push = [](ID3D12GraphicsCommandList* list, const void* data, uint32_t size, void* self) {
      auto& cards = *static_cast<TreeCards*>(self);
      Bake& bake = *cards.bake_;
      const Leaves leaves = {.texture = bake.tree->head.leaf_texture, .cutoff = bake.tree->head.leaf_cutoff, .trunk_triangles = bake.tree->head.trunk_triangles, .leaf_materials = bake.tree->head.barks | (bake.tree->head.bands << 8)};
      const uint64_t at = bake.constants_at + (uint64_t{bake.constants_used++} * CONSTANTS_BYTES);
      std::memcpy(bake.upload_data + at, data, size);
      std::memcpy(bake.upload_data + at + size, &leaves, sizeof(leaves));
      list->SetComputeRootShaderResourceView(ROOT_CONSTANTS, bake.upload->GetGPUVirtualAddress() + at);
      cards.host_.bind(list);
    };
    context_ = ommlod_dx12_createBakeContext(pipeline_.Get(), signature_.Get(), push, this);
    const D3D12_RESOURCE_DESC store = BufferDesc(STORE_BYTES, D3D12_RESOURCE_FLAG_NONE);
    rows_ = Buffer(ROWS_BYTES, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_NONE);
    return context_ != nullptr && rows_
           && SUCCEEDED(device->CreateReservedResource(&store, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(store_.GetAddressOf())));
  }

  // The add-on's block, looked for once a request until it is there (it is made with the first far card).
  bool Open(uint32_t game_process) {
    if (block_ != nullptr) return true;
    mapping_ = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, tree_species::BlockName(game_process).c_str());
    if (mapping_ == nullptr) return false;
    block_ = static_cast<tree_species::Block*>(MapViewOfFile(mapping_, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(tree_species::Block)));
    if (block_ == nullptr || block_->version != tree_species::BLOCK_VERSION) {
      if (block_ != nullptr) {
        UnmapViewOfFile(std::exchange(block_, nullptr));
      }
      CloseHandle(std::exchange(mapping_, nullptr));
      return false;
    }
    for (uint32_t& state : block_->states) {
      std::atomic_ref(state).store(tree_species::STATE_NONE, std::memory_order_release);
    }
    std::atomic_ref(block_->session).fetch_add(1, std::memory_order_release);
    return true;
  }

  // Every request, after the pictures' own work in `list` and before its first ray. `value`: what the GPU signals behind this list;
  // `completed`: what it has signalled. `new_bakes`: a tree that waits may start. True: something was recorded (heaps, signature and root
  // arguments are this class's now).
  bool Advance(ID3D12GraphicsCommandList4* list, uint64_t value, uint64_t completed, bool new_bakes = true) {
    if (block_ == nullptr || completed == UINT64_MAX) return false;
    std::erase_if(retired_, [&](const auto& retired) { return retired.first <= completed; });
#if !defined(TEST_TREE_CARDS_WHOLE_ONCE)  // tw_tree_cards' planted fault
    // Pass 1 reads the leaves' picture as pass 0 did (rt_hit_textures.hpp Whole: asked again in the list that dispatches). Its finest mip gone
    // since, the records would be of other holes than the micromaps: from the mesh again once it is whole. In the queue, not in place: other
    // trees go on, and the add-on's newer tree under this number takes its place there.
    if (bake_ && bake_->value <= completed && !bake_->failed && bake_->step == Step::OPACITY && !LeavesWhole(*bake_->tree)) {
      StartAgain();
    }
#endif
    if (bake_ && bake_->value <= completed) {
      if (!bake_->failed) {
        if (bake_->step == Step::COMPACT) {
          Finish(list);
        } else if (bake_->step == Step::OPACITY ? Records(list) : Compact(list)) {
          bake_->value = value;
          Take();
          return true;
        }
      }
      if (bake_) {  // failed, and the GPU is past what it recorded
        GiveUp(bake_->why);
      }
    }
    Take();
    // Its three places in the heap serve one bake at a time: none starts while a forgotten one may still run.
    if (!new_bakes || bake_ || !retired_.empty()) return false;
    // Never a guess from a coarser mip: a tree waits for its leaves' finest one.
    const auto ready = std::ranges::find_if(waiting_, [&](const std::shared_ptr<const Tree>& tree) { return LeavesWhole(*tree); });
    if (ready == waiting_.end()) return false;
    bake_ = std::make_unique<Bake>();
    bake_->tree = *ready;
    waiting_.erase(ready);
    if (!Opacity(list)) {
      GiveUp(bake_->why);
      return false;
    }
    bake_->value = value;
    return true;
  }

  // The list `value` stands behind never ran: its tree starts again from the mesh.
  void NotRun(uint64_t value) {
    if (!bake_ || bake_->value != value) return;
    if (bake_->placed != 0) {
      host_.unplace(bake_->tree->head.species);
    }
    StartAgain();
  }

  // A new scene (other trees under the numbers): all go, and the add-on's table says so at once. STATE_NONE, never STATE_READ: the meshes
  // are gone. `value`: the last request the GPU may still run. The cards that stand are the owner's to let go.
  void Forget(uint64_t value) {
    waiting_.clear();
#if __has_include("rt_recorder_build.h")  // as rt_d3d12.hpp's RENODX_RECORDER
    standing_.clear();
#endif
    if (bake_) {
      if (bake_->placed != 0) {
        host_.unplace(bake_->tree->head.species);
      }
      retired_.emplace_back(value, std::move(bake_));
    }
    for (uint32_t species = 1; species <= tree_species::MAX_SPECIES; ++species) Gone(species);
  }
  // One card was let go of.
#if defined(TEST_TREE_CARDS_GONE_READ)  // tw_tree_cards' planted fault
  void Gone(uint32_t species) { SetState(species, tree_species::STATE_READ); }
#else
  void Gone(uint32_t species) { SetState(species, tree_species::STATE_NONE); }
#endif

  // The rows' head: how many cards the frame placed and the radius of the largest (a float's bits), from `counted` (in COPY_SOURCE) at `offset`;
  // without it none. The processor can't say either: a card's size stands in its rows alone.
  void Head(ID3D12GraphicsCommandList4* list, ID3D12Resource* counted, uint64_t offset) {
    if (counted == nullptr && !std::exchange(head_set_, false)) return;
    Change(list, rows_.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
    if (counted != nullptr) {
      list->CopyBufferRegion(rows_.Get(), 0, counted, offset, 8);
      head_set_ = true;
    } else {
      const D3D12_GPU_VIRTUAL_ADDRESS head = rows_->GetGPUVirtualAddress();
      const std::array<D3D12_WRITEBUFFERIMMEDIATE_PARAMETER, 2> none = {{{.Dest = head, .Value = 0}, {.Dest = head + 4, .Value = 0}}};
      list->WriteBufferImmediate(static_cast<UINT>(none.size()), none.data(), nullptr);
    }
    Change(list, rows_.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);
  }
#if __has_include("rt_recorder_build.h")  // as rt_d3d12.hpp's RENODX_RECORDER
  [[nodiscard]] bool Baking() const { return bake_ != nullptr; }
  // The tree whose cards stand under this number, as the add-on sent it.
  [[nodiscard]] std::pair<const tree_species::Head*, std::span<const uint8_t>> Standing(uint32_t species) const {
    const Tree& tree = *standing_.at(species);
    return {&tree.head, tree.data};
  }
  // A standing tree whose leaves' picture is not whole now (0: none): a player could not bake it again from the recorded one.
  [[nodiscard]] uint32_t Unwhole() const {
    const auto found = std::ranges::find_if(standing_, [this](const auto& entry) { return !LeavesWhole(*entry.second); });
    return (found != standing_.end() ? found->first : 0);
  }
#endif
  // Both in D3D12_RESOURCE_STATE_COMMON between lists.
  [[nodiscard]] ID3D12Resource* Rows() const { return rows_.Get(); }
  [[nodiscard]] ID3D12Resource* Store() const { return store_.Get(); }  // blocks and records

 private:
  friend struct TreeCardsTest;  // tw_tree_cards reads a bake's opacity bits, which nothing keeps
  static constexpr uint32_t TILE = D3D12_TILED_RESOURCE_TILE_SIZE_IN_BYTES;
  static constexpr uint32_t STORE_TILES = static_cast<uint32_t>((STORE_BYTES + TILE - 1) / TILE);
  static constexpr uint32_t HEAP_TILES = 16;
  static constexpr uint32_t CONSTANTS_BYTES = 256;
  static constexpr uint32_t SUPER_SAMPLE = 2;  // [NV: forest_lod_config.h:78]
  static constexpr uint32_t PARAMS = CARDS * 2;
  enum class Step : uint8_t { OPACITY, RECORDS, COMPACT };
  enum DescriptorPlace : UINT { WORK, RECORDS, TOP_LEVEL };

  struct Leaves {  // tree_card_bake.hlsl TreeLeaves
    uint32_t texture = 0;
    float cutoff = 0.f;
    uint32_t trunk_triangles = 0;
    uint32_t leaf_materials = 0;
  };
  struct Tree {
    tree_species::Head head;
    std::vector<uint8_t> data;
  };
  struct Scene {  // [NV: ommlod_omm_bake.hlsl SceneDesc, then its one Geometry, natural layout]
    uint64_t geometries = 0;
    uint32_t triangle_count = 0;
    uint32_t vertex_count = 0;
    uint32_t plain_vertices = 0;
    uint32_t padding = 0;
    uint64_t positions = 0;
    uint64_t texcoord_normals = 0;
    uint64_t triangles = 0;
    uint64_t materials = 0;
  };
  static_assert(sizeof(Scene) == 56);
  struct OmmResult : ommlod_OmmResult {
    OmmResult() : ommlod_OmmResult{} {}
    OmmResult(const OmmResult&) = delete;
    OmmResult& operator=(const OmmResult&) = delete;
    ~OmmResult() { ommlod_destroyOmmResult(this); }
  };
  struct Bake {
    std::shared_ptr<const Tree> tree;
    Step step = Step::OPACITY;
    uint64_t value = 0;
    bool replaced = false;  // the add-on has sent another tree under this number since: the state is that one's
    bool failed = false;
    std::string why;
    OmmResult cards;
    std::array<uint32_t, OMMLOD_BAKE_HISTOGRAM_SIZE> histogram = {};
    std::array<ommlod_BakeInstance, 2> instances = {};  // the tree, its cards
    // One buffer for every input and output of the kernel but the records: all in one state at a time.
    ComPtr<ID3D12Resource> work;
    ComPtr<ID3D12Resource> upload;  // the same bytes, then the instances, the constants and the row
    uint8_t* upload_data = nullptr;
    ComPtr<ID3D12Resource> records;
    ComPtr<ID3D12Resource> readback;  // the count of records at 0, the compacted size at 8
    ComPtr<ID3D12Resource> sizes;
    ComPtr<ID3D12Resource> mesh_level;
    ComPtr<ID3D12Resource> top_level;
    ComPtr<ID3D12Resource> card_level;
    ComPtr<ID3D12Resource> micromaps;
    std::vector<ComPtr<ID3D12Resource>> scratch;
    uint64_t positions_at = 0;
    uint64_t indices_at = 0;
    uint64_t corners_at = 0;
    uint64_t links_at = 0;
    uint64_t descs_at = 0;
    uint64_t params_at = 0;
    uint64_t scene_at = 0;
    uint64_t opacity_at = 0;
    uint64_t blocks_at = 0;
    uint64_t blocks_bytes = 0;
    uint64_t counter_at = 0;
    uint64_t instances_at = 0;
    uint64_t constants_at = 0;
    uint32_t constants_used = 0;
    uint64_t row_at = 0;
    uint64_t compacted = 0;
    uint64_t placed = 0;
  };

  static D3D12_RESOURCE_DESC BufferDesc(uint64_t bytes, D3D12_RESOURCE_FLAGS flags) {
    return {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1},
            .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
  }
  ComPtr<ID3D12Resource> Buffer(uint64_t bytes, D3D12_HEAP_TYPE type, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON) const {
    const D3D12_HEAP_PROPERTIES heap = {.Type = type};
    const D3D12_RESOURCE_DESC desc = BufferDesc(bytes, flags);
    ComPtr<ID3D12Resource> buffer;
    device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(buffer.GetAddressOf()));
    return buffer;
  }
  static void Change(ID3D12GraphicsCommandList* list, ID3D12Resource* buffer, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    const D3D12_RESOURCE_BARRIER barrier = {
        .Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
        .Transition = {.pResource = buffer, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = before, .StateAfter = after}};
    list->ResourceBarrier(1, &barrier);
  }
  static void Written(ID3D12GraphicsCommandList* list) {
    const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
    list->ResourceBarrier(1, &barrier);
  }
  // NVIDIA's shader address: a place in the heap and a byte in that buffer [NV: ommlod_dx12.h].
  [[nodiscard]] uint64_t ShaderAddress(UINT descriptor, uint64_t byte = 0) const { return (uint64_t{first_descriptor_ + descriptor} << 32u) | byte; }
  [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE Descriptor(UINT descriptor) const {
    D3D12_CPU_DESCRIPTOR_HANDLE handle = heap_->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += SIZE_T{first_descriptor_ + descriptor} * device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    return handle;
  }
  void SetRaw(UINT descriptor, ID3D12Resource* buffer) const {
    const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D12_UAV_DIMENSION_BUFFER,
                                                   .Buffer = {.NumElements = static_cast<UINT>(buffer->GetDesc().Width / 4), .Flags = D3D12_BUFFER_UAV_FLAG_RAW}};
    device_->CreateUnorderedAccessView(buffer, nullptr, &view, Descriptor(descriptor));
  }
  void SetState(uint32_t species, tree_species::State state) {
    if (block_ != nullptr) {
      std::atomic_ref(block_->states[species - 1]).store(state, std::memory_order_release);
    }
  }
  void Refuse(uint32_t species, const std::string& why) {
    SetState(species, tree_species::STATE_REFUSED);
    host_.say(std::format("[TW ray tracing] Far tree {}: no cards for the rays ({}); its sun card stays.", species, why));
  }
  [[nodiscard]] bool LeavesWhole(const Tree& tree) const { return tree.head.bands == 0 || host_.whole(tree.head.leaf_texture); }
  // The bake ends without cards.
  void GiveUp(const std::string& why) {
    if (!bake_->replaced) {
      Refuse(bake_->tree->head.species, why);
    }
    bake_.reset();
  }
  // Its tree goes first again, from the mesh.
  void StartAgain() {
    if (!bake_->replaced) {
      waiting_.push_front(bake_->tree);
    }
    bake_.reset();
  }

  // The tree the add-on has sent: copied, so that the next can come while this one waits for its picture. Its state before `taken`.
  void Take() {
    const uint32_t sent = std::atomic_ref(block_->sent).load(std::memory_order_acquire);
    if (std::atomic_ref(block_->taken).load(std::memory_order_relaxed) == sent) return;
    auto tree = std::make_shared<Tree>();
    tree->head = block_->head;
    const tree_species::Head& head = tree->head;
    if (head.species != 0 && head.species <= tree_species::MAX_SPECIES) {
      // The newest under a number takes its place.
      std::erase_if(waiting_, [&](const std::shared_ptr<const Tree>& other) { return other->head.species == head.species; });
      if (bake_ && bake_->tree->head.species == head.species) {
        bake_->replaced = true;
      }
      if (head.vertices != 0 && head.indices != 0 && head.indices % 3 == 0 && head.vertices <= tree_species::DATA_BYTES / 20 && head.indices <= tree_species::DATA_BYTES / 4
          && tree_species::DataBytes(head.vertices, head.indices) <= tree_species::DATA_BYTES) {
        tree->data.assign(block_->data.begin(), block_->data.begin() + tree_species::DataBytes(head.vertices, head.indices));
      }
      if (const std::string wrong = Wrong(*tree); wrong.empty()) {
        SetState(head.species, tree_species::STATE_READ);
        waiting_.push_back(std::move(tree));
      } else {
        Refuse(head.species, wrong);
      }
    }
    std::atomic_ref(block_->taken).store(sent, std::memory_order_release);
  }
  // Another process wrote it: an index or a material past its list would be a read past a buffer on the card.
  static std::string Wrong(const Tree& tree) {
    const tree_species::Head& head = tree.head;
    if (tree.data.empty()) return "its size";
    if (head.barks > tree_species::MAX_BARKS || head.bands > tree_species::MAX_BANDS || head.barks + head.bands == 0 || head.barks + head.bands > tree_species::MAX_MATERIALS
        || head.trunk_triangles > head.indices / 3 || (head.bands == 0 && head.trunk_triangles != head.indices / 3) || (head.bands != 0 && head.leaf_texture == 0)) {
      return "its parts";
    }
    for (size_t axis = 0; axis < 3; ++axis) {
      if (!std::isfinite(head.box_low[axis]) || !std::isfinite(head.box_high[axis]) || head.box_low[axis] > head.box_high[axis]) return "its box";
    }
    const uint8_t* indices = tree.data.data() + (uint64_t{head.vertices} * 20);
    for (uint32_t index = 0; index < head.indices; ++index) {
      uint32_t vertex = 0;
      std::memcpy(&vertex, indices + (uint64_t{index} * 4), 4);
      if (vertex >= head.vertices) return "an index past its corners";
    }
    const uint8_t* materials = indices + (uint64_t{head.indices} * 4);
    if (std::any_of(materials, materials + (head.indices / 3), [&](uint8_t material) { return material >= head.barks + head.bands; })) {
      return "a material past its list";
    }
    return {};
  }

  // Nothing of this step is in the list.
  bool Fail(const std::string& why) {
    bake_->failed = true;
    bake_->why = why;
    return false;
  }
  // Failed with work of it already in the list: let go (and refused) once that request is done.
  bool Abandon(const std::string& why) {
    Fail(why);
    return true;
  }

  // An acceleration structure of the bake, its scratch kept until the bake ends.
  ComPtr<ID3D12Resource> Build(ID3D12GraphicsCommandList4* list, const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs,
                               const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC* info = nullptr) {
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
    device_->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &sizes);
    if (sizes.ResultDataMaxSizeInBytes == 0) return {};
    ComPtr<ID3D12Resource> result = Buffer(sizes.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                           D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
    ComPtr<ID3D12Resource> scratch = Buffer(std::max<uint64_t>(sizes.ScratchDataSizeInBytes, 256), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    if (!result || !scratch) return {};
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {.DestAccelerationStructureData = result->GetGPUVirtualAddress(), .Inputs = inputs,
                                                                      .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
    list->BuildRaytracingAccelerationStructure(&build, (info != nullptr) ? 1 : 0, info);
    Written(list);
    bake_->scratch.push_back(std::move(scratch));
    return result;
  }
  // The bake's top level: the tree, and its cards once they are there (address 0: an instance that nothing meets)
  // [NV: forest_dx12_accel.cpp appendMicromapGeometryBakeInputs, buildOmmBakeTlas].
  bool BuildTopLevel(ID3D12GraphicsCommandList4* list, uint64_t cards) {
    Bake& bake = *bake_;
    std::array<D3D12_RAYTRACING_INSTANCE_DESC, 2> descs = {};
    for (size_t index = 0; index < descs.size(); ++index) {
      std::memcpy(descs[index].Transform, bake.instances[index].transform, sizeof(descs[index].Transform));
      descs[index].InstanceMask = bake.instances[index].mask;
      descs[index].InstanceID = bake.instances[index].customIndex;
      descs[index].AccelerationStructure = (index == 0 ? bake.mesh_level->GetGPUVirtualAddress() : cards);
    }
    std::memcpy(bake.upload_data + bake.instances_at, descs.data(), sizeof(descs));  // the GPU is past the last request's
    bake.top_level = Build(list, {.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL,
                                  .Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE,
                                  .NumDescs = static_cast<UINT>(descs.size()),
                                  .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                                  .InstanceDescs = bake.upload->GetGPUVirtualAddress() + bake.instances_at});
    if (!bake.top_level) return false;
    const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE,
                                                  .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                  .RaytracingAccelerationStructure = {.Location = bake.top_level->GetGPUVirtualAddress()}};
    device_->CreateShaderResourceView(nullptr, &view, Descriptor(TOP_LEVEL));
    return true;
  }
  // A dispatch a level [NV: forest_dx12_accel.cpp dispatchOmmBakePasses].
  bool Dispatch(ID3D12GraphicsCommandList4* list, uint32_t pass) {
    const Bake& bake = *bake_;
    ID3D12DescriptorHeap* heap = heap_.Get();
    list->SetDescriptorHeaps(1, &heap);
    uint32_t first = 0;
    for (uint32_t level = 0; level < bake.histogram.size(); first += bake.histogram[level++]) {
      if (bake.histogram[level] == 0) continue;
      const ommlod_GpuOmmBakeConstants constants = {
          .paramsBufferAddress = ShaderAddress(WORK, bake.params_at + (uint64_t{first} * sizeof(ommlod_GpuOmmBakeParams))),
          .sceneAddress = ShaderAddress(WORK, bake.scene_at),
          .tlasAddress = ShaderAddress(TOP_LEVEL),
          .subdivisionLevel = level,
          .superSampleSubdivisionLevel = SUPER_SAMPLE,
          .passIndex = pass,
          .ommCount = bake.histogram[level],
      };
      if (ommlod_dx12_recordBake(context_, list, &constants) != 0) return false;
      Written(list);
    }
    return true;
  }

  // The first request: every input by NVIDIA's functions, the tree's own bottom level, pass 0 (which small triangles are closed).
  bool Opacity(ID3D12GraphicsCommandList4* list) {
    Bake& bake = *bake_;
    const tree_species::Head& head = bake.tree->head;
    ommlod_OmmOptions options = ommlod_getDefaultOmmOptions();
    options.targetOmmSubdivisionLevel = 4.f;  // [NV: forest_generator.hpp:238]
    options.targetOmmScale = 5.f;             // [NV: :239]
    options.superSampleSubdivisionLevel = SUPER_SAMPLE;
    options.flags = ommlod_OmmFlagTriangle;  // [NV: plant_lod_omm_proxy.cpp:569-578]
    // The library's box stands z up [NV: plant_lod_omm_proxy.cpp:599 hands over the plant's own box, forest_generator.hpp:381 takes the plant's
    // height from its z, Plant::transform swaps y and z later, forest_loader_speedtree_xml.cpp:2491-2492]: its card through x and y is the lying
    // one, half-way from the middle to the top. Ours stands y up: turned in, the corners turned back. Triangle 0 lies then, 1 is square to x and
    // 2 to z.
#if defined(TEST_TREE_CARDS_BOX_AS_IT_IS)  // tw_tree_cards' planted fault
    constexpr size_t TURN = 0;
#else
    constexpr size_t TURN = 1;
#endif
    std::array<float, 3> low = head.box_low;
    std::array<float, 3> high = head.box_high;
    std::ranges::rotate(low, low.end() - TURN);
    std::ranges::rotate(high, high.end() - TURN);
    if (ommlod_createOmmFromAABB(&bake.cards, low.data(), high.data(), 0, &options) != 0 || bake.cards.ommCount != CARDS || bake.cards.vertexCount != CARDS * 3
        || !std::ranges::equal(std::span(bake.cards.indices, CARDS * 3), std::views::iota(0u, CARDS * 3))) {  // the cards' bottom level has no indices
      return Fail("no cards from its box");
    }
    for (uint32_t corner = 0; corner < CARDS * 3; ++corner) {
      float* place = bake.cards.vertexPositions + (size_t{corner} * 3);
      std::rotate(place, place + TURN, place + 3);
    }
    const std::span<const ommlod_OmmDesc> descs(bake.cards.ommDescs, CARDS);
    if (std::ranges::any_of(descs, [](const ommlod_OmmDesc& desc) { return desc.subdivisionLevel > MAX_LEVEL; })) return Fail("a card finer than its room");
    std::array<float, 12> to_bake = {};
    float scale = 0.f;
    float radius = 0.f;
    constexpr uint32_t GEOMETRY = 0;
    ommlod_OmmBakeSetup setup = {};
    if (ommlod_computeBakeInstances(bake.instances.data(), to_bake.data(), &scale, &radius, head.box_low.data(), head.box_high.data(), nullptr, &GEOMETRY, 1, nullptr, 8.f, 0) != 2
        || ommlod_computeOmmBakeSetup(&setup, descs.data(), CARDS, SUPER_SAMPLE, 1) != 0 || setup.paramsCount != PARAMS) {
      return Fail("NVIDIA's setup refused it");
    }
    std::array<ommlod_GpuOmmTarget, PARAMS> targets = {};
    uint32_t group_offset = 0;  // one group: the whole tree
    if (ommlod_fillOmmBakeTargets(targets.data(), bake.cards.vertexPositions, 12, bake.cards.indices, descs.data(), CARDS, to_bake.data(), scale, 1) != PARAMS
        || ommlod_sortTargetsByGroup(targets.data(), PARAMS, nullptr) != 1 || ommlod_sortTargetsByGroup(targets.data(), PARAMS, &group_offset) != 1) {
      return Fail("NVIDIA's targets refused it");
    }

    const uint32_t triangles = head.indices / 3;
    uint64_t end = 0;
    const auto room = [&end](uint64_t bytes) { return std::exchange(end, end + ((bytes + 255) & ~uint64_t{255})); };
    bake.positions_at = room(uint64_t{head.vertices} * 12);
    const uint64_t attributes_at = room(uint64_t{head.vertices} * 8);
    bake.indices_at = room(uint64_t{head.indices} * 4);
    const uint64_t materials_at = room(uint64_t{triangles} * 4);
    const uint64_t groups_at = room(uint64_t{triangles} * 4);
    const uint64_t zeros_at = room(8);  // where the group's offsets start; the instances' first triangles
    const uint64_t group_offset_at = room(4);
    const uint64_t targets_at = room(sizeof(targets));
    bake.params_at = room(PARAMS * sizeof(ommlod_GpuOmmBakeParams));
    bake.scene_at = room(sizeof(Scene));
    bake.corners_at = room(CARDS * 36);
    bake.links_at = room(CARDS * 4);
    bake.descs_at = room(CARDS * sizeof(D3D12_RAYTRACING_OPACITY_MICROMAP_DESC));
    // What the kernel adds to starts at 0: sent as zeros with the rest.
    bake.opacity_at = room(setup.opacityBufferSize);
    bake.blocks_at = room(setup.sparseBlockBufferSize);
    bake.blocks_bytes = setup.sparseBlockBufferSize;
    bake.counter_at = room(setup.sparseAllocatorSize);
    const uint64_t work_bytes = end;
    bake.instances_at = room(2 * sizeof(D3D12_RAYTRACING_INSTANCE_DESC));
    bake.constants_at = room(uint64_t{2 * PARAMS} * CONSTANTS_BYTES);
    bake.row_at = room(sizeof(Row));
    bake.work = Buffer(work_bytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    bake.upload = Buffer(end, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
    bake.readback = Buffer(16, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    void* mapped = nullptr;
    if (!bake.work || !bake.upload || !bake.readback || FAILED(bake.upload->Map(0, nullptr, &mapped))) return Fail("no memory for its bake");
    bake.upload_data = static_cast<uint8_t*>(mapped);
    std::memset(bake.upload_data, 0, end);
    const auto put = [&bake](uint64_t at, const void* bytes, uint64_t count) { std::memcpy(bake.upload_data + at, bytes, count); };

    const uint8_t* data = bake.tree->data.data();
    const uint8_t* indices = data + (uint64_t{head.vertices} * 20);
    const uint8_t* materials = indices + (uint64_t{head.indices} * 4);
    put(bake.positions_at, data, uint64_t{head.vertices} * 12);
    put(attributes_at, data + (uint64_t{head.vertices} * 12), uint64_t{head.vertices} * 8);
    put(bake.indices_at, indices, uint64_t{head.indices} * 4);
    // The kernel's word a triangle: its material, and from bit 8 on its corners' crown values.
    std::vector<uint32_t> wide(materials, materials + triangles);
    const uint8_t* crowns = materials + triangles;
    for (uint32_t triangle = 0; triangle < triangles; ++triangle) {
      const uint8_t* of = crowns + (size_t{triangle} * 3);
      wide[triangle] |= (uint32_t{of[0]} << 8) | (uint32_t{of[1]} << 16) | (uint32_t{of[2]} << 24);
    }
    put(materials_at, wide.data(), uint64_t{triangles} * 4);
    put(group_offset_at, &group_offset, 4);
    put(targets_at, targets.data(), sizeof(targets));
    put(bake.corners_at, bake.cards.vertexPositions, CARDS * 36);
    put(bake.links_at, bake.cards.ommIndices, CARDS * 4);

    // Each card's part of the bits and of the blocks, laid out as computeOmmBakeSetup counts them.
    std::array<ommlod_OmmBakePerOmm, CARDS> parts = {};
    std::array<D3D12_RAYTRACING_OPACITY_MICROMAP_DESC, CARDS> micromaps = {};
    Row row = {};
    const auto tree_blocks = static_cast<uint32_t>((uint64_t{TREE_ROOM} * (head.species - 1)) / sizeof(ommlod_GpuOmmSparseBlock));
    uint32_t bits_bytes = 0;
    uint32_t blocks = 0;
    for (uint32_t card = 0; card < CARDS; ++card) {
      const uint32_t level = descs[card].micromapSubdivisionLevel;
      micromaps[card] = {.ByteOffset = bits_bytes, .SubdivisionLevel = static_cast<UINT16>(level), .Format = D3D12_RAYTRACING_OPACITY_MICROMAP_FORMAT_OC1_2_STATE};
      parts[card] = {.opacityDataAddress = ShaderAddress(WORK, bake.opacity_at + bits_bytes),
                     .sparseBlockBaseAddress = ShaderAddress(WORK, bake.blocks_at + (uint64_t{blocks} * sizeof(ommlod_GpuOmmSparseBlock)))};
      row.first_block[card] = tree_blocks + blocks;
      row.levels |= descs[card].subdivisionLevel << (4 * card);
      bits_bytes += std::max(4u, (1u << (2u * level)) / 8u);
      blocks += ((1u << (2u * descs[card].subdivisionLevel)) + 31u) / 32u;
    }
    put(bake.descs_at, micromaps.data(), sizeof(micromaps));
    const ommlod_OmmBakeAddresses addresses = {
        .targets = ShaderAddress(WORK, targets_at),
        .sparseData = ShaderAddress(RECORDS),
        .sparseAllocator = ShaderAddress(WORK, bake.counter_at),
        .perMicromapGeoGroupOffsets = ShaderAddress(WORK, group_offset_at),
        .perMicromapGeoGroupOffsetStart = ShaderAddress(WORK, zeros_at),
        .sourceTriangleGroup = ShaderAddress(WORK, groups_at),
        .groupInstanceOffsets = ShaderAddress(WORK, zeros_at),
        .materialIndex = ShaderAddress(WORK, materials_at),
    };
    std::array<ommlod_GpuOmmBakeParams, PARAMS> params = {};
    constexpr uint32_t TARGETS_A_PLANE = 2;  // one card, both faces [NV: plant_lod_omm_proxy.cpp ommsPerProjection 1 x kOmmBakeFaceCount]
    if (ommlod_fillOmmBakeParams(params.data(), descs.data(), CARDS, parts.data(), &addresses, 0, 0, radius, 0, TARGETS_A_PLANE, 1) != PARAMS) {
      return Fail("NVIDIA's parameters refused it");
    }
    std::ranges::stable_sort(params, {}, &ommlod_GpuOmmBakeParams::subdivisionLevel);
    ommlod_computeOmmBakeHistogram(bake.histogram.data(), params.data(), PARAMS);
    put(bake.params_at, params.data(), sizeof(params));
    const Scene scene = {.geometries = ShaderAddress(WORK, bake.scene_at + offsetof(Scene, triangle_count)),
                         .triangle_count = triangles,
                         .vertex_count = head.vertices,
                         .positions = ShaderAddress(WORK, bake.positions_at),
                         .texcoord_normals = ShaderAddress(WORK, attributes_at),
                         .triangles = ShaderAddress(WORK, bake.indices_at)};
    put(bake.scene_at, &scene, sizeof(scene));

    // The tree's row; it goes into the rows' buffer with its records.
    const auto corner = [&](uint32_t index) {
      uint32_t vertex = 0;
      std::array<float, 3> place = {};
      std::memcpy(&vertex, indices + (uint64_t{index} * 4), 4);
      std::memcpy(place.data(), data + (uint64_t{vertex} * 12), 12);
      return place;
    };
    std::array<float, tree_species::MAX_MATERIALS> areas = {};
    for (uint32_t triangle = head.trunk_triangles; triangle < triangles; ++triangle) {
      const std::array<float, 3> a = corner(triangle * 3);
      const std::array<float, 3> b = corner((triangle * 3) + 1);
      const std::array<float, 3> c = corner((triangle * 3) + 2);
      const std::array<float, 3> u = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
      const std::array<float, 3> v = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
      areas[materials[triangle]] += std::hypot((u[1] * v[2]) - (u[2] * v[1]), (u[2] * v[0]) - (u[0] * v[2]), (u[0] * v[1]) - (u[1] * v[0]));
    }
    // The material of a hit without a record: the leaves' band with the most area; bark 0 for a tree without leaves (no area at all here) [OURS: hers
    // is the first material, which is bark here, and most of a crown is leaves].
    const auto fall_back = static_cast<uint32_t>(std::ranges::max_element(areas) - areas.begin());
    row.levels |= (head.barks << 12) | (head.bands << 16) | (fall_back << 20);
    row.first_record = tree_blocks + (RECORDS_AT / sizeof(ommlod_GpuOmmSparseData));
    row.half_diagonal = 0.5f / scale;
    // Positive half floats; under the smallest normal one: 0.
    std::ranges::transform(head.uv_a_metre, row.uv_a_metre.begin(), [](float density) {
      const float held = std::clamp(density, 0.f, 65504.f);
      uint32_t bits = 0;
      std::memcpy(&bits, &held, 4);
      return static_cast<uint16_t>(bits < 0x38800000u ? 0u : (bits - 0x38000000u) >> 13u);
    });
    std::ranges::transform(head.band_crowns, row.band_crowns.begin(), [](float crown) { return static_cast<uint8_t>((std::clamp(crown, 0.f, 1.f) * 255.f) + 0.5f); });
    put(bake.row_at, &row, sizeof(row));

    SetRaw(WORK, bake.work.Get());
    list->CopyBufferRegion(bake.work.Get(), 0, bake.upload.Get(), 0, work_bytes);  // out of COMMON by itself, as every buffer
    Change(list, bake.work.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    const D3D12_RAYTRACING_GEOMETRY_DESC mesh = {
        .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
#ifndef TEST_TREE_CARDS_MET_TWICE  // tw_tree_cards' planted fault
        // The kernel adds up the coverage of every triangle a ray meets; without this the card may report one more than once [OURS: her mesh is opaque
        // and needs no such flag; our leaves have holes, so the kernel is asked for each].
        .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION,
#endif
        .Triangles = {.IndexFormat = DXGI_FORMAT_R32_UINT,
                      .VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
                      .IndexCount = head.indices,
                      .VertexCount = head.vertices,
                      .IndexBuffer = bake.work->GetGPUVirtualAddress() + bake.indices_at,
                      .VertexBuffer = {.StartAddress = bake.work->GetGPUVirtualAddress() + bake.positions_at, .StrideInBytes = 12}},
    };
    bake.mesh_level = Build(list, {.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL,
                                   .Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE,
                                   .NumDescs = 1,
                                   .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                                   .pGeometryDescs = &mesh});
    if (!bake.mesh_level || !BuildTopLevel(list, 0)) return Abandon("no memory for its scene");
    Change(list, bake.work.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    if (!Dispatch(list, 0)) return Abandon("NVIDIA's pass 0 refused it");
    Change(list, bake.work.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(bake.readback.Get(), 0, bake.work.Get(), bake.counter_at, 4);
    return true;
  }

  // The second one: the records' buffer of exactly their size, the micromaps and the cards' bottom level, pass 1 (the records).
  bool Records(ID3D12GraphicsCommandList4* list) {
    Bake& bake = *bake_;
    const tree_species::Head& head = bake.tree->head;
    const uint64_t records_bytes = (ReadBack() & 0xFFFFFFFFu) * 2 * sizeof(ommlod_GpuOmmSparseData);
    if (records_bytes == 0) return Fail("no ray met it");
    if (records_bytes > TREE_ROOM - RECORDS_AT) return Fail("more records than its room");
    bake.records = Buffer(records_bytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    bake.sizes = Buffer(16, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    if (!bake.records || !bake.sizes || !MapStore(head.species)) return Fail("no memory for its records");
    SetRaw(RECORDS, bake.records.Get());

    bake.step = Step::RECORDS;
    const uint64_t work = bake.work->GetGPUVirtualAddress();
    Change(list, bake.work.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    std::vector<D3D12_RAYTRACING_OPACITY_MICROMAP_HISTOGRAM_ENTRY> histogram;
    for (uint32_t level = 0; level < bake.histogram.size(); ++level) {
      if (bake.histogram[level] != 0) {  // of targets: two a card
        histogram.push_back({.Count = bake.histogram[level] / 2, .SubdivisionLevel = level, .Format = D3D12_RAYTRACING_OPACITY_MICROMAP_FORMAT_OC1_2_STATE});
      }
    }
    const D3D12_RAYTRACING_OPACITY_MICROMAP_ARRAY_DESC array = {
        .NumOmmHistogramEntries = static_cast<UINT>(histogram.size()),
        .pOmmHistogram = histogram.data(),
        .InputBuffer = work + bake.opacity_at,
        .PerOmmDescs = {.StartAddress = work + bake.descs_at, .StrideInBytes = sizeof(D3D12_RAYTRACING_OPACITY_MICROMAP_DESC)}};
    bake.micromaps = Build(list, {.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_OPACITY_MICROMAP_ARRAY,
                                  .Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE,
                                  .NumDescs = 1,
                                  .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                                  .pOpacityMicromapArrayDesc = &array});
    if (!bake.micromaps) return Abandon("no memory for its micromaps");
    const D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC triangles = {.IndexFormat = DXGI_FORMAT_UNKNOWN,
                                                                .VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
                                                                .VertexCount = CARDS * 3,  // in their order (Opacity asks)
                                                                .VertexBuffer = {.StartAddress = work + bake.corners_at, .StrideInBytes = 12}};
    const D3D12_RAYTRACING_GEOMETRY_OMM_LINKAGE_DESC linkage = {.OpacityMicromapIndexBuffer = {.StartAddress = work + bake.links_at, .StrideInBytes = 4},
                                                                .OpacityMicromapIndexFormat = DXGI_FORMAT_R32_UINT,
                                                                .OpacityMicromapArray = bake.micromaps->GetGPUVirtualAddress()};
    const D3D12_RAYTRACING_GEOMETRY_DESC cards = {.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_OMM_TRIANGLES,
                                                  .OmmTriangles = {.pTriangles = &triangles, .pOmmLinkage = &linkage}};
    Change(list, bake.sizes.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC compacted = {
        .DestBuffer = bake.sizes->GetGPUVirtualAddress(), .InfoType = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_COMPACTED_SIZE};
    bake.card_level = Build(list,
                            {.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL,
                             .Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_MINIMIZE_MEMORY | D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_COMPACTION
                                      | D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE,  // [NV: forest_dx12_accel.cpp:186-187]
                             .NumDescs = 1,
                             .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                             .pGeometryDescs = &cards},
                            &compacted);
    if (!bake.card_level || !BuildTopLevel(list, bake.card_level->GetGPUVirtualAddress())) return Abandon("no memory for its cards");
    Change(list, bake.work.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    Change(list, bake.records.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    if (!Dispatch(list, 1)) return Abandon("NVIDIA's pass 1 refused it");
    for (ID3D12Resource* written : {bake.work.Get(), bake.records.Get(), bake.sizes.Get()}) {
      Change(list, written, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    }
    // Into this tree's own room, which no ray reads before its card is placed.
    const uint64_t at = uint64_t{TREE_ROOM} * (head.species - 1);
    for (ID3D12Resource* kept : {store_.Get(), rows_.Get()}) Change(list, kept, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyBufferRegion(store_.Get(), at, bake.work.Get(), bake.blocks_at, bake.blocks_bytes);
    list->CopyBufferRegion(store_.Get(), at + RECORDS_AT, bake.records.Get(), 0, records_bytes);
    list->CopyBufferRegion(rows_.Get(), uint64_t{head.species} * sizeof(Row), bake.upload.Get(), bake.row_at, sizeof(Row));
    for (ID3D12Resource* kept : {store_.Get(), rows_.Get()}) Change(list, kept, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);
    list->CopyBufferRegion(bake.readback.Get(), 8, bake.sizes.Get(), 0, 8);
    return true;
  }

  // The third one: the cards' bottom level into a place of its real size.
  bool Compact(ID3D12GraphicsCommandList4* list) {
    Bake& bake = *bake_;
    bake.compacted = ReadBack(8);
    if (bake.compacted == 0) return Fail("its cards have no size");
    bake.placed = host_.place(bake.tree->head.species, bake.compacted);
    if (bake.placed == 0) return Fail("no memory for its cards' place");
    bake.step = Step::COMPACT;
    list->CopyRaytracingAccelerationStructure(bake.placed, bake.card_level->GetGPUVirtualAddress(), D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_COMPACT);
    Written(list);
    return true;
  }

  void Finish(ID3D12GraphicsCommandList* list) {
    Bake& bake = *bake_;
    const tree_species::Head& head = bake.tree->head;
    Card card = {.species = head.species, .box_low = head.box_low, .box_high = head.box_high, .bottom_level = bake.placed, .bytes = bake.compacted, .micromaps = std::move(bake.micromaps)};
    std::copy_n(bake.cards.vertexPositions, card.corners.size(), card.corners.begin());
    if (!host_.stands(list, std::move(card))) {
      GiveUp("no room for its corners");
      return;
    }
#if __has_include("rt_recorder_build.h")  // as rt_d3d12.hpp's RENODX_RECORDER
    standing_[head.species] = bake.tree;
#endif
    if (!bake.replaced) {
      SetState(head.species, tree_species::STATE_BAKED);
    }
    bake_.reset();
  }

  uint64_t ReadBack(SIZE_T at = 0) const {
    const D3D12_RANGE range = {.Begin = at, .End = at + 8};
    void* mapped = nullptr;
    uint64_t value = 0;
    if (FAILED(bake_->readback->Map(0, &range, &mapped))) return 0;
    std::memcpy(&value, static_cast<const uint8_t*>(mapped) + at, sizeof(value));
    const D3D12_RANGE none = {};
    bake_->readback->Unmap(0, &none);
    return value;
  }

  // Memory under a tree's room in the store: tiles of 1 MB heaps, mapped on the queue before this request's list; kept for the session.
  bool MapStore(uint32_t species) {
    const uint64_t begin = uint64_t{TREE_ROOM} * (species - 1);
    for (auto tile = static_cast<uint32_t>(begin / TILE); tile <= (begin + TREE_ROOM - 1) / TILE; ++tile) {
      if (mapped_.test(tile)) continue;
      const auto used = static_cast<uint32_t>(mapped_.count());
      if (used / HEAP_TILES == heaps_.size()) {
        const D3D12_HEAP_DESC desc = {.SizeInBytes = uint64_t{HEAP_TILES} * TILE, .Properties = {.Type = D3D12_HEAP_TYPE_DEFAULT}, .Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS};
        ComPtr<ID3D12Heap> heap;
        if (FAILED(device_->CreateHeap(&desc, IID_PPV_ARGS(heap.GetAddressOf())))) return false;
        heaps_.push_back(std::move(heap));
      }
      const D3D12_TILED_RESOURCE_COORDINATE place = {.X = tile};
      const D3D12_TILE_REGION_SIZE size = {.NumTiles = 1};
      const D3D12_TILE_RANGE_FLAGS flags = D3D12_TILE_RANGE_FLAG_NONE;
      const UINT offset = used % HEAP_TILES;
      const UINT count = 1;
      queue_->UpdateTileMappings(store_.Get(), 1, &place, &size, heaps_[used / HEAP_TILES].Get(), 1, &flags, &offset, &count, D3D12_TILE_MAPPING_FLAG_NONE);
      mapped_.set(tile);
    }
    return true;
  }

  ComPtr<ID3D12Device5> device_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<ID3D12DescriptorHeap> heap_;
  UINT first_descriptor_ = 0;
  Host host_;
  ComPtr<ID3D12RootSignature> signature_;
  ComPtr<ID3D12PipelineState> pipeline_;
  ommlod_Dx12BakeContext* context_ = nullptr;
  ComPtr<ID3D12Resource> rows_;
  ComPtr<ID3D12Resource> store_;
  std::vector<ComPtr<ID3D12Heap>> heaps_;
  std::bitset<STORE_TILES> mapped_;
  HANDLE mapping_ = nullptr;
  tree_species::Block* block_ = nullptr;
  std::deque<std::shared_ptr<const Tree>> waiting_;
  std::unique_ptr<Bake> bake_;
#if __has_include("rt_recorder_build.h")  // as rt_d3d12.hpp's RENODX_RECORDER
  std::unordered_map<uint32_t, std::shared_ptr<const Tree>> standing_;  // for a recording's snapshot
#endif
  bool head_set_ = false;  // not none
  std::vector<std::pair<uint64_t, std::unique_ptr<Bake>>> retired_;  // forgotten while the GPU may still run them
};

}  // namespace twattila::dlaa_helper
