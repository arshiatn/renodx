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
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

#include "../dlaa_bridge.h"
#include "../rt_material_forms.h"
#include "./nrd_d3d12.hpp"  // SigmaFault
#include "../rt_moving_values.hpp"

namespace twattila::dlaa_helper {

// A handle that the add-on made in this process for it to open.
struct CloseTaken {
  void operator()(void* handle) const { CloseHandle(handle); }
};
using TakenHandle = std::unique_ptr<void, CloseTaken>;

// One trace request's materials as the add-on sent them (dlaa_bridge.h RtMaterialData), copied before its answer (main.cpp).
struct MaterialTables {
  // The records under their numbers, RT_MATERIALS at most: those below the request's rt_material_count are written and stay as they are.
  std::shared_ptr<const dlaa_bridge::RtMaterial[]> materials;
  std::vector<dlaa_bridge::RtSurface> surfaces;  // the placed draws', then those of what moves
  uint32_t placed = 0;                           // how many are the placed draws'
  std::vector<std::array<uint8_t, dlaa_bridge::RT_CONSTANT_ROW_BYTES>> places;
  std::array<TakenHandle, dlaa_bridge::RT_GROUND_SUMS> ground_sums;  // Shared::rt_ground_sums; null: none came
};

// The draws' materials on the card, for the rays' hits (rt_hit_materials.hlsli, space 5 of the caller's descriptor table).
//
// Which lists may read what: up to three requests are on their way, and all read one live table. So no view changes while one may run:
// what each trace writes anew stands in two halves of one buffer [NV: RTXDI FullSample PrepareLightsPass.cpp, one light buffer, its
// halves in turns], and HitFrame::entries_first, copied in the trace's own list, says which half is the last. Views are written where a
// buffer is made or grows, after the caller's wait for its queue. The halves turn with rt_place alone, as its descs do.
//
// How long a surface lives: a draw's stands in a ring for its trace alone; what is placed takes a copy beside its entry, as Remix's
// instances keep their own [NV: dxvk-remix rtx_instance_manager.h:67], and a kept placement hands it on from half to half.
//
// What moves is captured as drawn, every frame, many draws in one BLAS: a hit's place in the TLAS is the BLAS's. Its record names it: a word a
// record (hit_words) has the surface's number and the first of the entries behind both halves, one an instance of the draw [NV: RTXPT
// SubInstanceData.h:38, FastHitShaders.hlsl:43: found by InstanceID + GeometryIndex, as here]. They live for their trace alone, so one tail will do.
//
// A ray in last frame's scene reads that frame's (hit_last): what a trace writes over goes into the caller's buffer first (KeepLast), the rest
// stands: the half that this trace does not write, the ring's last surfaces, a mesh's own. What belongs to the thing itself, its textures and
// constants, is the same in both [NV: Falcor Scene.slang:487-500 getVertexData: attributes the same, the last frame's matrices].
class HitMaterialData {
 public:
  template <typename T>
  using ComPtr = Microsoft::WRL::ComPtr<T>;

  struct Upload {
    ComPtr<ID3D12Resource> buffer;
    uint8_t* data = nullptr;
  };

  static constexpr size_t SLOTS = 3;
  static constexpr UINT VIEWS_READ = 28;
  static constexpr UINT VIEWS_WRITTEN = 6;
  static constexpr UINT DESCRIPTORS = VIEWS_READ + VIEWS_WRITTEN;
  static constexpr UINT ENTRY_BYTES = 128;
  static constexpr UINT SURFACE_BYTES = 128;
  static constexpr UINT CORNER_BYTES = 3 * dlaa_bridge::RT_VERTEX_VALUE_BYTES;  // a triangle's
  static constexpr UINT BLEND_BYTES = 26 * 16;
  static constexpr uint32_t BLENDS = 65536;
  static constexpr uint32_t RING_SURFACES = 32768;
  static constexpr uint32_t MOVING_ENTRIES = 65536;  // behind the placed instances' two halves: the instances of what moves, a frame
  static_assert(MOVING_ENTRIES == HIT_LAST_MOVING_ENTRIES && ENTRY_BYTES == HIT_LAST_ENTRY_BYTES);
  static constexpr UINT WORD_BYTES = 8;              // a record's
  static constexpr uint32_t PLACES_BYTES = dlaa_bridge::RT_CONSTANT_ROWS * dlaa_bridge::RT_CONSTANT_ROW_BYTES;
  // An upload: the frame, the ground's words before the game's constants, the jobs, the places, the materials.
  static constexpr uint64_t GROUND_OFFSET = 256;
  static constexpr uint64_t JOBS_OFFSET = 512;
  static constexpr uint64_t PLACES_OFFSET = JOBS_OFFSET + (uint64_t{dlaa_bridge::RT_ALL_SURFACES} * sizeof(dlaa_bridge::RtSurface));
  static constexpr uint64_t MATERIALS_OFFSET = PLACES_OFFSET + PLACES_BYTES;
  static constexpr uint64_t UPLOAD_BYTES = MATERIALS_OFFSET + (uint64_t{dlaa_bridge::RT_MATERIALS} * sizeof(dlaa_bridge::RtMaterial));
  // Its first is never given: a surface's number 0 is none. A request's: a trace's and the see-through layers' behind it (BeginLayers).
  static_assert(1 + ((dlaa_bridge::RT_ALL_SURFACES + dlaa_bridge::RT_LAYER_DRAWS) * (SLOTS + 1)) + dlaa_bridge::RT_ALL_SURFACES <= RING_SURFACES);

  // For a room of `capacity` placed instances, two halves each, the entries with what moves behind them.
  struct Room {
    ComPtr<ID3D12Resource> entries;
    ComPtr<ID3D12Resource> surfaces;
  };
  static constexpr uint64_t EntriesBytes(uint32_t capacity) { return ((uint64_t{capacity} * 2) + MOVING_ENTRIES) * ENTRY_BYTES; }
  static constexpr uint64_t SurfacesBytes(uint32_t capacity) { return uint64_t{capacity} * 2 * SURFACE_BYTES; }
  // A room's video memory.
  static constexpr uint64_t RoomBytes(uint32_t capacity) { return EntriesBytes(capacity) + SurfacesBytes(capacity); }
  template <typename MakeBuffer>
  static bool MakeRoom(uint32_t capacity, const MakeBuffer& buffer, Room* made) {
    made->entries = buffer(EntriesBytes(capacity), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
    made->surfaces = buffer(SurfacesBytes(capacity), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
    return made->entries && made->surfaces;
  }
  // KeepLast's buffer.
  static constexpr uint64_t LastBytes(uint32_t records) { return HIT_LAST_WORDS + (uint64_t{records} * WORD_BYTES); }
  // What Make takes of the video memory, without the pools' heaps (its frame and its ground's words are not counted, a few KB).
  static constexpr uint64_t OwnBytes(uint32_t records) {
    return (uint64_t{RING_SURFACES} * SURFACE_BYTES) + (uint64_t{dlaa_bridge::RT_MATERIALS} * sizeof(dlaa_bridge::RtMaterial)) + PLACES_BYTES
           + (uint64_t{records} * WORD_BYTES);
  }

  // Empty views at rt_hit_materials.hlsli's registers, t0 to t27 and u0 to u5, from `first` in the caller's heap on, and `tables` - 1
  // times more, each `table_views` further: every table of the caller's holds the live ones.
  void MakeViews(ID3D12Device* device, ID3D12DescriptorHeap* live, ID3D12DescriptorHeap* heap, UINT first, UINT tables, UINT table_views) {
    device_ = device;
    descriptor_size_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    first_ = live->GetCPUDescriptorHandleForHeapStart();
    first_.ptr += uint64_t{first} * descriptor_size_;
    others_ = heap->GetCPUDescriptorHandleForHeapStart();
    others_.ptr += uint64_t{first} * descriptor_size_;
    tables_ = tables;
    table_views_ = table_views;
    NoViews();
  }

  // Everything but the room and the add-on's four, with no list on the card that reads the views. `buffer`: RtScene12::Buffer;
  // `corners` (CORNER_BYTES a still triangle, at its place in the position pool) and `blends` are pools the caller maps by their use; `records`:
  // how many the caller's scene has, still ones too. False: no memory.
  template <typename MakeBuffer>
  bool Make(const MakeBuffer& buffer, ComPtr<ID3D12Resource> corners, ComPtr<ID3D12Resource> blends, uint32_t records) {
    const auto on_card = [&](uint64_t bytes, D3D12_RESOURCE_FLAGS flags) { return buffer(bytes, D3D12_HEAP_TYPE_DEFAULT, flags, D3D12_RESOURCE_STATE_COMMON); };
    corners_ = std::move(corners);
    blends_ = std::move(blends);
    ring_ = on_card(uint64_t{RING_SURFACES} * SURFACE_BYTES, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    materials_ = on_card(uint64_t{dlaa_bridge::RT_MATERIALS} * sizeof(dlaa_bridge::RtMaterial), D3D12_RESOURCE_FLAG_NONE);
    places_ = on_card(PLACES_BYTES, D3D12_RESOURCE_FLAG_NONE);
    frame_ = on_card(sizeof(Frame), D3D12_RESOURCE_FLAG_NONE);
    water_heights_ = on_card(sizeof(Frame::water_heights), D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    ground_ = on_card(GROUND_REGISTERS * 16, D3D12_RESOURCE_FLAG_NONE);
    words_ = on_card(uint64_t{records} * WORD_BYTES, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    bool made = corners_ && blends_ && ring_ && materials_ && places_ && frame_ && water_heights_ && ground_ && words_;
    for (Upload& upload : uploads_) {
      upload.buffer = buffer(UPLOAD_BYTES, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
      made = made && upload.buffer && SUCCEEDED(upload.buffer->Map(0, nullptr, reinterpret_cast<void**>(&upload.data)));
    }
    if (!made) {
      Reset();
      return false;
    }
    Read(1, words_.Get(), WORD_BYTES, records);
    Read(2, ring_.Get(), SURFACE_BYTES, RING_SURFACES);
    Read(3, materials_.Get(), sizeof(dlaa_bridge::RtMaterial), dlaa_bridge::RT_MATERIALS);
    Read(4, corners_.Get(), CORNER_BYTES, static_cast<UINT>(corners_->GetDesc().Width / CORNER_BYTES));
    Read(8, frame_.Get(), offsetof(Frame, moving_first), 1);
    Read(12, ground_.Get(), 16, GROUND_REGISTERS);
    Read(16, blends_.Get(), BLEND_BYTES, BLENDS);
    Read(17, places_.Get(), 0, PLACES_BYTES / 4);
    Written(1, ring_.Get(), SURFACE_BYTES, RING_SURFACES);
    Written(2, words_.Get(), WORD_BYTES, records);
    Written(3, blends_.Get(), BLEND_BYTES, BLENDS);
    return true;
  }
  [[nodiscard]] bool Made() const { return static_cast<bool>(frame_); }

  // Made's opposite, with no list on the card that reads them. The room comes back: a list still being recorded may have filled it.
  Room Reset() {
    if (first_.ptr != 0) NoViews();
    corners_.Reset();
    blends_.Reset();
    ring_.Reset();
    materials_.Reset();
    places_.Reset();
    frame_.Reset();
    water_heights_.Reset();
    ground_.Reset();
    words_.Reset();
    ground_sums_ = {};
    ground_generation_ = 0;
    capacity_ = 0;
    uploads_ = {};
    shared_ = {};
    shared_generation_.reset();
    moving_values_.Lose();
    last_stands_ = false;
    material_generation_.reset();
    material_count_ = 0;
    blend_places_.clear();
    free_blends_.clear();
    blends_end_ = 0;
    return std::exchange(room_, {});
  }

  // The add-on's stream-output buffers by their legacy handles [NV: KickstartRT interop_d3d11/src/PersistentWorkingSet.cpp:84, :91].
  // `wait`: for the caller's queue, before the views are written. False: one could not be opened, or the wait failed.
  template <typename Wait>
  bool OpenShared(const dlaa_bridge::Shared& shared, const Wait& wait) {
    if (shared_generation_ == shared.rt_values_generation) return shared_[0] != nullptr;
    if (!wait()) return false;
    shared_ = {};
    moving_values_.Lose();
    const std::array<uint64_t, 4> handles = {shared.rt_vertex_values, shared.rt_instance_values, shared.rt_material_constants, shared.rt_moving_values};
    bool opened = true;
    for (size_t index = 0; index < handles.size(); ++index) {
      opened = opened && SUCCEEDED(device_->OpenSharedHandle(reinterpret_cast<HANDLE>(static_cast<uintptr_t>(handles[index])), IID_PPV_ARGS(shared_[index].GetAddressOf())));
    }
    if (!opened) {
      shared_ = {};
    }
    shared_generation_ = shared.rt_values_generation;
    ReadShared();
    return opened;
  }

  // For a request without materials: the add-on lets its buffers go, and the card has their memory back once nobody holds them. `wait` as
  // OpenShared's: without it they stay until the next such request.
  template <typename Wait>
  void CloseShared(const Wait& wait) {
    if (!shared_[0] || !wait()) return;
    shared_ = {};
    moving_values_.Lose();
    shared_generation_.reset();
    ReadShared();
  }

  // The ground's sums for this request's hits: those that came with it (`sums`), or the ones held; without a size or under another number
  // they go. `wait` as OpenShared's. False: new ones could not be opened (said once by the caller): the hits read the far maps, as past the
  // last level.
  template <typename Wait>
  bool OpenGround(const dlaa_bridge::Shared& shared, std::array<TakenHandle, dlaa_bridge::RT_GROUND_SUMS> sums, const Wait& wait) {
    const uint32_t wanted = shared.rt_ground_size != 0 ? shared.rt_ground_generation : 0u;
    const bool came = wanted != 0 && std::ranges::all_of(sums, [](const TakenHandle& sum) { return sum != nullptr; });
    if (ground_generation_ == wanted || (ground_generation_ == 0 && !came)) return true;
    if (!wait()) return false;
    ground_sums_ = {};
    ground_generation_ = 0;
    if (came) {
      for (size_t index = 0; index < sums.size(); ++index) {
        if (FAILED(device_->OpenSharedHandle(sums[index].get(), IID_PPV_ARGS(ground_sums_[index].GetAddressOf())))) {
          ground_sums_ = {};
          break;
        }
      }
      // Held also when they would not open: the same ones would not the next time either.
      ground_generation_ = wanted;
    }
    for (UINT sum = 0; sum < dlaa_bridge::RT_GROUND_SUMS; ++sum) ReadSum(sum);
    return !came || ground_sums_[0] != nullptr;
  }
  // Shared::rt_ground_held.
  [[nodiscard]] uint32_t GroundGeneration() const { return ground_generation_; }
  // For as long as this scene lives no hit reads the levels: the add-on need not make any.
  void RefuseGround() { ground_generation_ = dlaa_bridge::RT_GROUND_REFUSED; }
  // Behind it: a new scene asks for them again.
  void AskGroundAgain() { ground_generation_ = 0; }
  // What the levels take on the card, with the depths that the add-on keeps beside them.
  [[nodiscard]] uint64_t GroundBytes() const {
    if (!ground_sums_[0]) return 0;
    const D3D12_RESOURCE_DESC desc = ground_sums_[0]->GetDesc();
    return dlaa_bridge::GroundLevelBytes(desc.Height, desc.DepthOrArraySize);
  }

  // The room for `capacity` placed instances, with the last half's of the room before (`last_half`), in `list`. The caller has waited for
  // its queue; it releases the room handed back once the card is past this list.
  Room UseRoom(ID3D12GraphicsCommandList* list, Room room, uint32_t capacity, uint32_t last_half) {
    if (room_.entries) {
      for (const auto& [from, to, bytes] : {std::tuple{room_.entries.Get(), room.entries.Get(), ENTRY_BYTES}, std::tuple{room_.surfaces.Get(), room.surfaces.Get(), SURFACE_BYTES}}) {
        list->CopyBufferRegion(to, uint64_t{last_half} * capacity * bytes, from, uint64_t{last_half} * capacity_ * bytes, uint64_t{capacity_} * bytes);
      }
      Barriers(list, std::array{room.entries.Get(), room.surfaces.Get()}, D3D12_RESOURCE_STATE_COPY_DEST, READ_STATE);
    }
    last_stands_ = false;  // only the half that this trace reads came along
    Read(0, room.entries.Get(), ENTRY_BYTES, (capacity * 2) + MOVING_ENTRIES);
    Read(21, room.surfaces.Get(), SURFACE_BYTES, capacity * 2);
    Written(0, room.entries.Get(), ENTRY_BYTES, (capacity * 2) + MOVING_ENTRIES);
    Written(4, room.surfaces.Get(), SURFACE_BYTES, capacity * 2);
    capacity_ = capacity;
    return std::exchange(room_, std::move(room));
  }

  // The request's surfaces (none: it brings no materials) for `slot`, whose last list is done: their new materials and where each shader
  // keeps which constant go to the card in `list`. Then MovingSurface for each capture that has one, and SurfaceNumber for each placed draw.
  void Begin(ID3D12GraphicsCommandList* list, size_t slot, const dlaa_bridge::Shared& shared, MaterialTables tables) {
    surface_count_ = static_cast<uint32_t>(tables.surfaces.size());
    placed_count_ = tables.placed;
    last_moving_entries_ = std::exchange(moving_entries_, 0);
    if (surface_count_ == 0) return;
    ++requests_;
    moving_turn_ = 1 - moving_turn_;
    if (ring_next_ + surface_count_ > RING_SURFACES) {
      ring_next_ = 1;
    }
    ring_first_ = std::exchange(ring_next_, ring_next_ + surface_count_);
    jobs_ = std::move(tables.surfaces);
    materials_sent_ = std::move(tables.materials);
    SendMaterials(list, uploads_[slot], shared, materials_sent_.get(), tables.places);
  }

  // The see-through layers' surfaces (rt_layer_scene.hpp), behind a trace and with nothing of what is kept here for it: the new materials go to
  // the card by the caller's `upload`, a WriteJobs of its own and rt_material_draws' constants come back. The caller has looked that each fits.
  struct LayerJobs {
    D3D12_GPU_VIRTUAL_ADDRESS jobs = 0;
    std::array<uint32_t, 2> constants = {};  // the first in the ring, how many
  };
  LayerJobs BeginLayers(ID3D12GraphicsCommandList* list, const Upload& upload, const dlaa_bridge::Shared& shared, const MaterialTables& tables) {
    const auto count = static_cast<uint32_t>(tables.surfaces.size());
    if (ring_next_ + count > RING_SURFACES) {
      ring_next_ = 1;
    }
    const uint32_t first = std::exchange(ring_next_, ring_next_ + count);
    SendMaterials(list, upload, shared, tables.materials.get(), tables.places);
    std::memcpy(upload.data + JOBS_OFFSET, tables.surfaces.data(), count * sizeof(dlaa_bridge::RtSurface));
    return {.jobs = upload.buffer->GetGPUVirtualAddress() + JOBS_OFFSET, .constants = {first, count}};
  }
  // For the layers: whether the add-on's buffers that they need are open, and the entries behind the trace's own moving ones.
  [[nodiscard]] bool TakesLayers(const dlaa_bridge::Shared& shared) const { return frame_ && room_.entries && shared_[0] && shared_generation_ == shared.rt_values_generation; }
  [[nodiscard]] uint32_t EntriesLeft() const { return MOVING_ENTRIES - moving_entries_; }
  [[nodiscard]] uint32_t FirstEntryLeft() const { return (capacity_ * 2) + moving_entries_; }

  // The ring's number for a placed draw's RtPlacement::surface, 0: none. A blend of textures takes its place among the blends' constants,
  // one for each mesh (its record) and material [OURS OP-290: Remix's surface holds every constant itself; a blend's 416 bytes beside each placed
  // copy would be four times the rest]. `*no_blend`: none was left, the draw has no material.
  uint32_t SurfaceNumber(uint32_t word, uint32_t record, bool* no_blend) {
    const uint32_t number = word & dlaa_bridge::RT_SURFACE_NUMBER;
    if (number == 0 || number > placed_count_) return 0;
    if (!TakeBlend(record, &jobs_[number - 1])) {
      *no_blend = true;
      return 0;
    }
    return ring_first_ + number - 1;
  }

  // The same for a capture of what moves, `corners` from `first_vertex` in the scene's vertices on, whose Shared::rt_capture_surfaces is `number`.
  // A blend of textures keeps two places for each surface's number, in turns: they are written anew every frame, and last frame's still stands.
  struct Moving {
    uint32_t surface = 0;      // in the ring; 0: none
    uint32_t first_entry = 0;  // its first instance's
    uint32_t instances = 0;
    uint32_t rows = 0;  // texels of its instances' rows behind its corners, where they brought values
  };
  Moving MovingSurface(uint32_t number, uint32_t first_vertex, uint32_t corners, bool* no_blend) {
    const uint32_t moving = number - dlaa_bridge::RT_SURFACES - 1;  // 0, a capture without one, is past every count too
    if (moving >= surface_count_ - placed_count_) return {};
    dlaa_bridge::RtSurface& job = jobs_[placed_count_ + moving];
    moving_values_.Add(job.first_value, corners);
    if (job.instance_corners == 0 || job.instance_corners % 3 != 0 || corners % job.instance_corners != 0 || corners > dlaa_bridge::RT_MOVING_VALUES
        || job.first_value > dlaa_bridge::RT_MOVING_VALUES - corners || corners / job.instance_corners > MOVING_ENTRIES - moving_entries_) {
      return {};
    }
    if (!TakeBlend(MOVING_BLENDS + moving, &job)) {
      *no_blend = true;
      return {};
    }
    job.padding[JOB_BLEND_NEW] = 1;
    job.first_vertex = first_vertex;
    const uint32_t instances = corners / job.instance_corners;
    return {.surface = ring_first_ + placed_count_ + moving,
            .first_entry = (capacity_ * 2) + std::exchange(moving_entries_, moving_entries_ + instances),
            .instances = instances,
            .rows = (job.layout == MATERIAL_LAYOUT_RIGID ? instances * 4 : 0u)};
  }

  // Whether the last trace's materials can be read beside this one's: after this trace's last MovingSurface, before WriteFrame.
  [[nodiscard]] bool LastStands() const { return last_stands_ && moving_values_.Stand(); }
  // The last trace's frame, entries of what moved and words into `last` (LastBytes; hit_last), before this one writes its own. `ranges`: its
  // records, the first and how many.
  void KeepLast(ID3D12GraphicsCommandList* list, ID3D12Resource* last, std::span<const std::array<uint32_t, 2>> ranges) const {
    const std::array read = {frame_.Get(), room_.entries.Get(), words_.Get()};
    Barriers(list, read, READ_STATE, D3D12_RESOURCE_STATE_COPY_SOURCE);
    Barriers(list, std::array{last}, READ_STATE, D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyBufferRegion(last, 0, frame_.Get(), 0, sizeof(Frame));
    if (last_moving_entries_ != 0) {
      list->CopyBufferRegion(last, HIT_LAST_ENTRIES, room_.entries.Get(), uint64_t{capacity_} * 2 * ENTRY_BYTES, uint64_t{last_moving_entries_} * ENTRY_BYTES);
    }
    for (const auto& [first, count] : ranges) {
      if (count == 0) continue;
      list->CopyBufferRegion(last, HIT_LAST_WORDS + (uint64_t{first} * WORD_BYTES), words_.Get(), uint64_t{first} * WORD_BYTES, uint64_t{count} * WORD_BYTES);
    }
    Barriers(list, std::array{last}, D3D12_RESOURCE_STATE_COPY_DEST, READ_STATE);
    Barriers(list, read, D3D12_RESOURCE_STATE_COPY_SOURCE, READ_STATE);
  }
  // hit_last's view; null: none. With no list on the card that reads it.
  void ReadLast(ID3D12Resource* last) const { Read(LAST_VIEW, last, 0, last != nullptr ? static_cast<UINT>(last->GetDesc().Width / 4) : 4u); }

  // The mesh of `record` is gone and no list on the card reads it any more.
  void Forget(uint32_t record) {
    const auto first = blend_places_.lower_bound(uint64_t{record} << 32);
    const auto end = blend_places_.upper_bound((uint64_t{record} << 32) | UINT32_MAX);
    for (const auto& [pair, blend] : std::ranges::subrange(first, end)) free_blends_.push_back(blend.place);
    blend_places_.erase(first, end);
  }

  // How far the caller must have mapped the blends' pool.
  [[nodiscard]] uint64_t BlendBytes() const { return uint64_t{blends_end_} * BLEND_BYTES; }

  // rt_material_draws' jobs for its t8: the placed draws' after every SurfaceNumber, those of what moves (`moving`) after every MovingSurface.
  // With their root constants (the first in the ring, how many) the caller's to bind, each dispatch between two DrawsWritten.
  [[nodiscard]] D3D12_GPU_VIRTUAL_ADDRESS WriteJobs(size_t slot, bool moving) const {
    const uint32_t first = moving ? placed_count_ : 0u;
    const uint64_t offset = JOBS_OFFSET + (uint64_t{first} * sizeof(dlaa_bridge::RtSurface));
    std::memcpy(uploads_[slot].data + offset, jobs_.data() + first, JobConstants(moving)[1] * sizeof(dlaa_bridge::RtSurface));
    return uploads_[slot].buffer->GetGPUVirtualAddress() + offset;
  }
  [[nodiscard]] std::array<uint32_t, 2> JobConstants(bool moving) const {
    if (moving) return {ring_first_ + placed_count_, surface_count_ - placed_count_};
    return {ring_first_, placed_count_};
  }
  void DrawsWritten(ID3D12GraphicsCommandList* list, bool begin) const {
    Barriers(list, std::array{ring_.Get(), blends_.Get()}, begin ? READ_STATE : D3D12_RESOURCE_STATE_UNORDERED_ACCESS, begin ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : READ_STATE);
  }
  // Around the scene data's dispatch that writes what moves its words and entries.
  void WordsWritten(ID3D12GraphicsCommandList* list, bool begin) const {
    Barriers(list, std::array{room_.entries.Get(), words_.Get()}, begin ? READ_STATE : D3D12_RESOURCE_STATE_UNORDERED_ACCESS, begin ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : READ_STATE);
  }
  // `count` records' words from `first_record` on, out of `from` at `offset`.
  void CopyWords(ID3D12GraphicsCommandList* list, uint32_t first_record, ID3D12Resource* from, uint64_t offset, uint32_t count) const {
    Barriers(list, std::array{words_.Get()}, READ_STATE, D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyBufferRegion(words_.Get(), uint64_t{first_record} * WORD_BYTES, from, offset, uint64_t{count} * WORD_BYTES);
    Barriers(list, std::array{words_.Get()}, D3D12_RESOURCE_STATE_COPY_DEST, READ_STATE);
  }
  // Around rt_place's dispatches.
  void EntriesWritten(ID3D12GraphicsCommandList* list, bool begin) const {
    Barriers(list, std::array{room_.entries.Get(), room_.surfaces.Get()}, begin ? READ_STATE : D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
             begin ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : READ_STATE);
  }

  // A new mesh's corners, `triangles` of them from `first_corner` in the add-on's values on, to their place in the pool.
  void CopyCorners(ID3D12GraphicsCommandList* list, uint32_t first_corner, uint32_t triangle, uint32_t triangles) const {
    list->CopyBufferRegion(corners_.Get(), uint64_t{triangle} * CORNER_BYTES, shared_[0].Get(), uint64_t{first_corner} * dlaa_bridge::RT_VERTEX_VALUE_BYTES,
                           uint64_t{triangles} * CORNER_BYTES);
  }
  void CornersCopied(ID3D12GraphicsCommandList* list) const { Barriers(list, std::array{corners_.Get()}, D3D12_RESOURCE_STATE_COPY_DEST, READ_STATE); }

  // Where rt_water_heights.hlsl writes, at its start again; WriteFrame of the same list, told `water`, takes what it wrote.
  D3D12_GPU_VIRTUAL_ADDRESS BeginWaterHeights(ID3D12GraphicsCommandList* list, size_t slot) {
    constexpr Frame NONE;
    std::memcpy(uploads_[slot].data + offsetof(Frame, water_heights), &NONE.water_heights, sizeof(NONE.water_heights));
    Barriers(list, std::array{water_heights_.Get()}, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyBufferRegion(water_heights_.Get(), 0, uploads_[slot].buffer.Get(), offsetof(Frame, water_heights), sizeof(NONE.water_heights));
    Barriers(list, std::array{water_heights_.Get()}, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    return water_heights_->GetGPUVirtualAddress();
  }

  // The trace's HitFrame. `half`: where rt_place wrote this trace's entries; none: it did not run, no placed instance has one.
  // `level_bias`: rt_material.hlsli MaterialLevelBias. `ground`: the request, if its block has the ground's fields; null: it has no material.
  void WriteFrame(ID3D12GraphicsCommandList* list, size_t slot, std::optional<uint32_t> half, const std::array<float, 3>& camera, float level_bias,
                  const dlaa_bridge::Shared* ground, bool water) {
    const Frame frame = {.entries_first = half ? *half * capacity_ : UINT32_MAX, .camera = camera, .level_bias = level_bias, .moving_first = capacity_ * 2};
    std::memcpy(uploads_[slot].data, &frame, sizeof(frame));
    // Said, not left to the state that a list's first copy gives by itself: KeepLast has read it in this list.
    Barriers(list, std::array{frame_.Get()}, READ_STATE, D3D12_RESOURCE_STATE_COPY_DEST);
    // Around the game's values, which the add-on's buffer has.
    list->CopyBufferRegion(frame_.Get(), 0, uploads_[slot].buffer.Get(), 0, offsetof(Frame, values));
    list->CopyBufferRegion(frame_.Get(), offsetof(Frame, level_bias), uploads_[slot].buffer.Get(), offsetof(Frame, level_bias), sizeof(Frame) - offsetof(Frame, level_bias));
    if (water) {
      Barriers(list, std::array{water_heights_.Get()}, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
      list->CopyBufferRegion(frame_.Get(), offsetof(Frame, water_heights), water_heights_.Get(), 0, sizeof(Frame::water_heights));
      Barriers(list, std::array{water_heights_.Get()}, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
    }
    if (shared_[2]) {
      list->CopyBufferRegion(frame_.Get(), offsetof(Frame, values), shared_[2].Get(), dlaa_bridge::RT_FRAME_CONSTANTS_FIRST, sizeof(Frame::values));
    }
    std::array<std::array<uint32_t, 4>, GROUND_CONSTANTS> words = {};
    if (ground != nullptr && shared_[2] && shared_generation_ == ground->rt_values_generation) {
      if (ground_sums_[0] && ground->rt_ground_size != 0) {
        std::memcpy(words[GROUND_LEVELS].data(), ground->rt_ground_levels, sizeof(ground->rt_ground_levels));
      }
      words[GROUND_FRAME] = {ground->rt_ground_join, ground->rt_ground_blends};
      std::memcpy(words[GROUND_MAPS].data(), ground->rt_ground_maps, sizeof(ground->rt_ground_maps));
      list->CopyBufferRegion(ground_.Get(), GROUND_CONSTANTS * 16, shared_[2].Get(), dlaa_bridge::RT_GROUND_CONSTANTS_FIRST, dlaa_bridge::RT_GROUND_CONSTANT_BYTES);
    }
    std::memcpy(uploads_[slot].data + GROUND_OFFSET, words.data(), sizeof(words));
    list->CopyBufferRegion(ground_.Get(), 0, uploads_[slot].buffer.Get(), GROUND_OFFSET, sizeof(words));
    Barriers(list, std::array{frame_.Get(), ground_.Get()}, D3D12_RESOURCE_STATE_COPY_DEST, READ_STATE);
    surface_count_ = 0;
    moving_values_.EndTrace();
    last_stands_ = true;
  }
  // After WriteFrame, before `slot`'s list runs: this trace's hits on what is placed find no entry.
  void NoEntries(size_t slot) const {
    constexpr uint32_t NONE = UINT32_MAX;
    std::memcpy(uploads_[slot].data + offsetof(Frame, entries_first), &NONE, sizeof(NONE));
  }

#if __has_include("rt_recorder_build.h")
  // The recorder's and the player's (rt_d3d12.hpp SaveRecordingState, LoadRecordingState; tests only).

  // The buffers that a trace reads what earlier ones wrote from, by a recording's names; between two lists each rests in READ_STATE.
  enum StoredBuffer : uint8_t { STORED_ENTRIES, STORED_SURFACES, STORED_CORNERS, STORED_BLENDS, STORED_RECORDS, STORED_COUNT };
  [[nodiscard]] std::array<std::pair<const char*, ID3D12Resource*>, STORED_COUNT> StoredBuffers() const {
    return {{{"material_entries", room_.entries.Get()},
             {"material_surfaces", room_.surfaces.Get()},
             {"material_corners", corners_.Get()},
             {"material_blend_pool", blends_.Get()},
             {"material_records", materials_.Get()}}};
  }
  // What stands beside them on the processor's side.
  struct Kept {
    uint32_t material_count = 0;
    uint32_t material_generation = 0;
    uint32_t blends_end = 0;
    std::vector<std::array<uint32_t, 3>> blends;  // a mesh's record, a material's number, their place
    std::vector<uint32_t> free_blends;
  };
  [[nodiscard]] Kept Keep() const {
    Kept kept = {.material_count = material_count_, .material_generation = material_generation_.value_or(0), .blends_end = blends_end_, .free_blends = free_blends_};
    for (const auto& [pair, blend] : blend_places_) kept.blends.push_back({static_cast<uint32_t>(pair >> 32), static_cast<uint32_t>(pair), blend.place});
    return kept;
  }
  // Kept of another process, before the first Begin here: that one counts to 1, so no pair looks new.
  void Load(const Kept& kept) {
    material_count_ = kept.material_count;
    material_generation_ = kept.material_generation;
    blends_end_ = kept.blends_end;
    free_blends_ = kept.free_blends;
    blend_places_.clear();
    for (const auto& [record, material, place] : kept.blends) blend_places_.emplace((uint64_t{record} << 32) | material, BlendPlace{.place = place});
  }
  // The add-on's: OpenShared's four and their number, OpenGround's.
  [[nodiscard]] const std::array<ComPtr<ID3D12Resource>, 4>& ValueBuffers() const { return shared_; }
  [[nodiscard]] std::optional<uint32_t> ValuesGeneration() const { return shared_generation_; }
  [[nodiscard]] const std::array<ComPtr<ID3D12Resource>, dlaa_bridge::RT_GROUND_SUMS>& GroundSums() const { return ground_sums_; }
#endif

 private:
  // rt_hit_materials.hlsli HitFrame.
  struct Frame {
    uint32_t entries_first = 0;
    std::array<float, 3> camera = {};
    std::array<float, dlaa_bridge::RT_FRAME_VALUES> values = {};
    float level_bias = 0.f;
    std::array<uint32_t, 2> water_heights = {UINT32_MAX, 0u};  // none
    uint32_t moving_first = 0;  // of the entries, what moves': behind what t8 shows, for hit_last alone
  };
  static_assert(offsetof(Frame, moving_first) == 64 && offsetof(Frame, moving_first) == HIT_LAST_MOVING_FIRST && sizeof(Frame) <= HIT_LAST_ENTRIES);
  static_assert(GROUND_OFFSET + (GROUND_CONSTANTS * 16) <= JOBS_OFFSET);
  static_assert(GROUND_CONSTANT_REGISTERS * 16 == dlaa_bridge::RT_GROUND_CONSTANT_BYTES && GROUND_MAP_COUNT == dlaa_bridge::RT_GROUND_MAPS);
  // The places and the materials that are new since the last request, by `upload` (UPLOAD_BYTES at least).
  void SendMaterials(ID3D12GraphicsCommandList* list, const Upload& upload, const dlaa_bridge::Shared& shared, const dlaa_bridge::RtMaterial* materials,
                     const std::vector<std::array<uint8_t, dlaa_bridge::RT_CONSTANT_ROW_BYTES>>& places) {
    if (material_generation_ != shared.rt_material_generation) {
      material_generation_ = shared.rt_material_generation;
      material_count_ = 0;
      last_stands_ = false;
    }
    const size_t places_bytes = places.size() * dlaa_bridge::RT_CONSTANT_ROW_BYTES;
    std::memcpy(upload.data + PLACES_OFFSET, places.data(), places_bytes);
    list->CopyBufferRegion(places_.Get(), 0, upload.buffer.Get(), PLACES_OFFSET, places_bytes);
    std::vector<ID3D12Resource*> copied = {places_.Get()};
    if (const uint32_t count = std::min(shared.rt_material_count, dlaa_bridge::RT_MATERIALS); count > material_count_) {
      constexpr uint64_t BYTES = sizeof(dlaa_bridge::RtMaterial);
      const uint64_t offset = MATERIALS_OFFSET + (material_count_ * BYTES);
      std::memcpy(upload.data + offset, materials + material_count_, (count - material_count_) * BYTES);
      list->CopyBufferRegion(materials_.Get(), material_count_ * BYTES, upload.buffer.Get(), offset, (count - material_count_) * BYTES);
      copied.push_back(materials_.Get());
      material_count_ = count;
    }
    Barriers(list, copied, D3D12_RESOURCE_STATE_COPY_DEST, READ_STATE);
  }

  static constexpr D3D12_RESOURCE_STATES READ_STATE = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
  // rt_material_draws.hlsl Job's in RtSurface::padding.
  static constexpr size_t JOB_BLEND = 0;
  static constexpr size_t JOB_BLEND_NEW = 1;
  static constexpr uint32_t MOVING_BLENDS = 0xFFFF0000u;  // in a record's place in blend_places_: past every record
  static_assert(dlaa_bridge::RT_MOVING_SURFACES <= UINT32_MAX - MOVING_BLENDS);

  // The place of `job`'s blend of textures for the mesh of `record`, if its material is one. False: none is left.
  bool TakeBlend(uint32_t record, dlaa_bridge::RtSurface* job) {
    const uint32_t material = job->material;
    if (material >= material_count_ || (materials_sent_[material].form & MATERIAL_KIND) != MATERIAL_KIND_BLEND) return true;
    const auto [place, added] = blend_places_.try_emplace((uint64_t{record} << 32) | (record < MOVING_BLENDS ? material : moving_turn_), BlendPlace{.request = requests_});
    if (added && free_blends_.empty() && blends_end_ == BLENDS) {
      blend_places_.erase(place);
      return false;
    }
    if (added) {
      if (free_blends_.empty()) {
        place->second.place = blends_end_++;
      } else {
        place->second.place = free_blends_.back();
        free_blends_.pop_back();
      }
    }
    job->padding[JOB_BLEND] = place->second.place + 1;
    // For every draw of the request that made the place: what stands there is still another pair's.
    job->padding[JOB_BLEND_NEW] = place->second.request == requests_ ? 1u : 0u;
    return true;
  }

  [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE Descriptor(UINT place) const { return {.ptr = (place < table_views_ ? first_ : others_).ptr + (uint64_t{place} * descriptor_size_)}; }

  // rt_material_hits.hlsli hit_ground_sums, t9 to t11.
  static constexpr UINT GROUND_SUMS_VIEW = 9;
  static constexpr UINT LAST_VIEW = 27;
  void ReadSum(UINT sum) const {
    ID3D12Resource* const resource = ground_sums_[sum].Get();
    const D3D12_SHADER_RESOURCE_VIEW_DESC view = {
        .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
        .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .Texture2DArray = {.MipLevels = 1, .ArraySize = resource != nullptr ? resource->GetDesc().DepthOrArraySize : 1u},
    };
    for (UINT table = 0; table < tables_; ++table) device_->CreateShaderResourceView(resource, &view, Descriptor((table * table_views_) + GROUND_SUMS_VIEW + sum));
  }

  // Empty views at every register, of the kind its shader declares.
  void NoViews() {
    ground_sums_ = {};
    for (UINT view = 0; view < VIEWS_READ; ++view) {
      if (view >= GROUND_SUMS_VIEW && view < GROUND_SUMS_VIEW + dlaa_bridge::RT_GROUND_SUMS) {
        ReadSum(view - GROUND_SUMS_VIEW);
      } else if (view == LAST_VIEW) {
        ReadLast(nullptr);
      } else {
        Read(view, nullptr, 16, 1);
      }
    }
    for (UINT view = 0; view < VIEWS_WRITTEN; ++view) Written(view, nullptr, 16, 1);
  }

  // `stride` 0: a raw view, `count` its words.
  void Read(UINT shader_register, ID3D12Resource* resource, UINT stride, UINT count) const {
    const D3D12_SHADER_RESOURCE_VIEW_DESC view = {
        .Format = stride != 0 ? DXGI_FORMAT_UNKNOWN : DXGI_FORMAT_R32_TYPELESS,
        .ViewDimension = D3D12_SRV_DIMENSION_BUFFER,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .Buffer = {.NumElements = count, .StructureByteStride = stride, .Flags = stride != 0 ? D3D12_BUFFER_SRV_FLAG_NONE : D3D12_BUFFER_SRV_FLAG_RAW},
    };
    for (UINT table = 0; table < tables_; ++table) device_->CreateShaderResourceView(resource, &view, Descriptor((table * table_views_) + shader_register));
  }
  // Those of the add-on's buffers that a shader reads.
  void ReadShared() const {
    Read(14, shared_[1].Get(), 16, dlaa_bridge::RT_INSTANCE_VALUES * (dlaa_bridge::RT_INSTANCE_VALUE_BYTES / 16));
    // As long as the add-on made it: the see-through layers' stand behind the ground's (RT_LAYER_CONSTANTS_FIRST).
    Read(15, shared_[2].Get(), 16, static_cast<UINT>(((shared_[2] && !SigmaFault(L"layer_constants")) ? shared_[2]->GetDesc().Width : dlaa_bridge::RT_MATERIAL_CONSTANT_BYTES) / 16));
    Read(26, shared_[3].Get(), dlaa_bridge::RT_VERTEX_VALUE_BYTES, dlaa_bridge::RT_MOVING_VALUES);
  }
  void Written(UINT shader_register, ID3D12Resource* resource, UINT stride, UINT count) const {
    const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.ViewDimension = D3D12_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = count, .StructureByteStride = stride}};
    for (UINT table = 0; table < tables_; ++table) {
      device_->CreateUnorderedAccessView(resource, nullptr, &view, Descriptor((table * table_views_) + VIEWS_READ + shader_register));
    }
  }

  static void Barriers(ID3D12GraphicsCommandList* list, std::span<ID3D12Resource* const> resources, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    for (ID3D12Resource* resource : resources) {
      barriers.push_back({.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                          .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = before, .StateAfter = after}});
    }
    list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
  }

  ID3D12Device* device_ = nullptr;  // the caller's
  D3D12_CPU_DESCRIPTOR_HANDLE first_ = {};   // in the live table
  D3D12_CPU_DESCRIPTOR_HANDLE others_ = {};  // in the heap of the tables behind it
  UINT descriptor_size_ = 0;
  UINT tables_ = 0;
  UINT table_views_ = 0;
  Room room_;  // t0 and u0, t21 and u4
  uint32_t capacity_ = 0;
  ComPtr<ID3D12Resource> corners_;    // t4
  ComPtr<ID3D12Resource> blends_;     // t16, u3
  ComPtr<ID3D12Resource> ring_;       // t2, u1
  ComPtr<ID3D12Resource> materials_;  // t3
  ComPtr<ID3D12Resource> places_;     // t17
  ComPtr<ID3D12Resource> frame_;      // t8
  ComPtr<ID3D12Resource> water_heights_;
  ComPtr<ID3D12Resource> ground_;     // t12
  ComPtr<ID3D12Resource> words_;      // t1, u2
  std::array<ComPtr<ID3D12Resource>, dlaa_bridge::RT_GROUND_SUMS> ground_sums_;  // t9 to t11, the add-on's
  std::atomic<uint32_t> ground_generation_ = 0;  // theirs; 0: none. Read on the request thread too.
  std::array<Upload, SLOTS> uploads_;
  std::array<ComPtr<ID3D12Resource>, 4> shared_;  // the add-on's: the corners' values, the instances' (t14), the constants (t15), what moves' corners (t26)
  std::optional<uint32_t> shared_generation_;
  std::optional<uint32_t> material_generation_;
  uint32_t material_count_ = 0;  // on the card
  // This request's.
  std::shared_ptr<const dlaa_bridge::RtMaterial[]> materials_sent_;
  std::vector<dlaa_bridge::RtSurface> jobs_;
  uint32_t surface_count_ = 0;
  uint32_t placed_count_ = 0;
  uint32_t moving_entries_ = 0;
  uint32_t last_moving_entries_ = 0;  // the last trace's, until this one writes its own
  uint32_t moving_turn_ = 0;          // which of a moving surface's two places its blend takes
  MovingValueRanges moving_values_;
  bool last_stands_ = false;  // a trace wrote its frame, and since then neither the room nor the materials' numbers changed
  uint32_t ring_first_ = 1;
  uint32_t ring_next_ = 1;
  struct BlendPlace {
    uint32_t place = 0;    // among the blends' constants
    uint32_t request = 0;  // the one that made it
  };
  // By a mesh's record and a material's number: a record's stand together (Forget); what moves by its surface's number (MOVING_BLENDS).
  std::map<uint64_t, BlendPlace> blend_places_;
  std::vector<uint32_t> free_blends_;
  uint32_t blends_end_ = 0;
  uint32_t requests_ = 0;  // with materials, so far
};

}  // namespace twattila::dlaa_helper
