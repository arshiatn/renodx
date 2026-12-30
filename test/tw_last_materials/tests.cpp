/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Last frame's materials for the rays in its scene (R-2735): the add-on's ring of what moves (rt_moving_values.hpp), and the helper's answer
// whether the last trace's still stand with what it copies of them (rt_hit_material_data.hpp KeepLast). NVIDIA room: none, these are our tables'
// places and no light. Bars: exact.
//   plain   the ring alone, on the processor.
//   card    the tables on the graphics card (a shared ticket), D3D12's debug layer on where it is installed.
// run.ps1 builds copies of the two headers with a fault each, which must fail.

#include <windows.h>

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <random>
#include <string_view>
#include <vector>

#include "rt_hit_material_data.hpp"
#include "rt_moving_values.hpp"

namespace {

using Microsoft::WRL::ComPtr;
using twattila::MovingValueRanges;
using twattila::MovingValueRing;
using twattila::dlaa_helper::HitMaterialData;
using twattila::dlaa_helper::MaterialTables;
namespace bridge = twattila::dlaa_bridge;

int failures = 0;
void Check(bool held, const char* what) {
  std::printf("%s %s\n", held ? "PASS" : "FAIL", what);
  if (!held) ++failures;
}

// Frames by random sizes: each corner's owner by hand, against the ring's places and the helper's answer.
void Plain() {
  constexpr uint32_t ROOM = MovingValueRing::ROOM;
  MovingValueRing ring;
  MovingValueRanges ranges;
  std::mt19937 random(7);
  // The buffer by hand, in cells of a 1024th; every draw is whole cells.
  constexpr uint32_t CELL = ROOM / 1024;
  std::vector<uint32_t> owner(1024, UINT32_MAX);
  bool own_kept = true;
  bool answers = true;
  bool half_stands = true;
  uint32_t largest_last = 0;
  uint32_t stood = 0;
  uint32_t gone = 0;
  uint32_t refused = 0;
  uint32_t wrapped = 0;
  std::vector<std::array<uint32_t, 2>> last;
  for (uint32_t frame = 0; frame < 4000; ++frame) {
    const uint32_t wanted = random() % 1400;  // of 1024 cells
    std::vector<std::array<uint32_t, 2>> now;
    uint32_t cells = 0;
    uint32_t largest = 0;
    while (cells < wanted) {
      const uint32_t draw = 1 + (random() % ((frame % 3 == 0) ? 700 : 40));
      if (!ring.Find(draw * CELL)) {
        ++refused;
        break;
      }
      const bool goes_on = ring.GoesOn(draw * CELL);
      const uint32_t end_before = now.empty() ? UINT32_MAX : now.back()[0] + now.back()[1];
      const uint32_t first = ring.Take(draw * CELL) / CELL;
      own_kept = own_kept && first + draw <= 1024 && (now.empty() || goes_on == (first == end_before));
      wrapped += (!now.empty() && first == 0) ? 1u : 0u;
      for (uint32_t cell = first; cell < std::min(first + draw, 1024u); ++cell) {
        own_kept = own_kept && owner[cell] != frame;  // no draw over another of its own frame
        owner[cell] = frame;
      }
      ranges.Add(first * CELL, draw * CELL);
      now.push_back({first, draw});
      cells += draw;
      largest = std::max(largest, draw);
    }
    bool stands = frame != 0;
    for (const auto& [first, count] : last) {
      for (uint32_t cell = first; cell < first + count; ++cell) stands = stands && owner[cell] == frame - 1;
    }
    answers = answers && ranges.Stand() == stands;
    uint32_t last_cells = 0;
    for (const auto& [first, count] : last) last_cells += count;
    // Each of the two may leave less than a draw of its own free at the buffer's end.
    if (frame != 0 && cells + last_cells + largest + largest_last <= 1024) half_stands = half_stands && stands;
    (stands ? stood : gone) += 1;
    ranges.EndTrace();
    ring.EndFrame();
    last = std::move(now);
    largest_last = largest;
  }
  std::printf("  4000 frames: the last one's values stood under %u, were gone under %u; %u wraps, %u frames without room for a draw\n", stood, gone, wrapped, refused);
  Check(own_kept, "a frame's draws stand in the buffer, none over another, and follow each other where the ring says so");
  Check(answers, "the helper says by the ranges alone whether the last frame's values stand");
  Check(half_stands && stood > 500 && gone > 500 && wrapped > 500 && refused > 100, "two frames that fit both stand; every case came");
  MovingValueRing whole;
  whole.Take(3 * CELL);
  whole.EndFrame();
  Check(whole.Find(ROOM) == 0u && !whole.Find(ROOM + 3), "a draw as large as the buffer fits an empty frame, a larger one none");
}

class Card {
 public:
  bool Create() {
    if (ComPtr<ID3D12Debug> debug; SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(debug.GetAddressOf())))) {
      debug->EnableDebugLayer();
    } else {
      std::printf("  without D3D12's debug layer\n");
    }
    constexpr D3D12_COMMAND_QUEUE_DESC QUEUE = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    const D3D12_DESCRIPTOR_HEAP_DESC heap = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = HitMaterialData::DESCRIPTORS};
    if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_12_1, IID_PPV_ARGS(device_.GetAddressOf())))
        || FAILED(device_->CreateCommandQueue(&QUEUE, IID_PPV_ARGS(queue_.GetAddressOf())))
        || FAILED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(allocator_.GetAddressOf())))
        || FAILED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_.Get(), nullptr, IID_PPV_ARGS(list_.GetAddressOf())))
        || FAILED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence_.GetAddressOf())))
        || FAILED(device_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(heap_.GetAddressOf())))) {
      return false;
    }
    device_.As(&messages_);
    last_ = Buffer(HitMaterialData::LastBytes(RECORDS), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COMMON);
    upload_ = Buffer(UPLOAD_BYTES, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
    readback_ = Buffer(HitMaterialData::LastBytes(RECORDS), D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    data_.MakeViews(device_.Get(), heap_.Get(), heap_.Get(), 0, 1, HitMaterialData::DESCRIPTORS);
    auto materials = std::shared_ptr<bridge::RtMaterial[]>(new bridge::RtMaterial[bridge::RT_MATERIALS]);
    materials[0].form = MATERIAL_KIND_BLEND;
    materials_ = materials;
    shared_->rt_material_count = 1;
    shared_->rt_material_generation = 1;
    return last_ && upload_ && readback_ && Make(CAPACITY);
  }
  bool Make(uint32_t capacity) {
    const auto pool = [&](uint64_t bytes) { return Buffer(bytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON); };
    if (!data_.Make([this](auto... of) { return Buffer(of...); }, pool(uint64_t{1024} * HitMaterialData::CORNER_BYTES),
                    pool(uint64_t{HitMaterialData::BLENDS} * HitMaterialData::BLEND_BYTES), RECORDS)) {
      return false;
    }
    data_.ReadLast(last_.Get());
    return UseRoom(capacity);
  }
  bool UseRoom(uint32_t capacity) {
    HitMaterialData::Room room;
    if (!HitMaterialData::MakeRoom(capacity, [this](auto... of) { return Buffer(of...); }, &room)) return false;
    let_go_.push_back(data_.UseRoom(list_.Get(), std::move(room), capacity, half_));
    capacity_ = capacity;
    return true;
  }
  void LetGo() { let_go_.push_back(data_.Reset()); }

  // A trace with moving draws of these values {first, corners}; its words and entries are numbers of its own. True: `stands` was the helper's
  // answer and, where it says so, what it kept is what the trace before wrote.
  bool Trace(const std::vector<std::array<uint32_t, 2>>& moving, bool stands) {
    ++trace_;
    MaterialTables tables;
    if (!moving.empty()) {
      tables.materials = materials_;
      tables.placed = 1;
      tables.surfaces.resize(1);
      for (const auto& [first, corners] : moving) tables.surfaces.push_back({.layout = 1, .first_value = first, .instance_corners = 3});
      tables.places.resize(1);
    }
    data_.Begin(list_.Get(), slot_, *shared_, std::move(tables));
    uint32_t entries = 0;
    bool no_blend = false;
    bool taken = true;
    for (uint32_t draw = 0; draw < moving.size(); ++draw) {
      const auto surface = data_.MovingSurface(bridge::RT_SURFACES + 1 + draw, 0, moving[draw][1], &no_blend);
      taken = taken && surface.surface != 0 && surface.first_entry == (capacity_ * 2) + entries;
      entries += surface.instances;
    }
    const bool answered = data_.LastStands();
    if (answered) data_.KeepLast(list_.Get(), last_.Get(), RANGES);

    Written now = {.entries_first = half_ * capacity_, .moving_first = capacity_ * 2, .entries = std::vector<uint32_t>(size_t{entries} * (HitMaterialData::ENTRY_BYTES / 4)),
                   .words = std::vector<uint32_t>(size_t{RECORDS} * 2)};
    for (uint32_t word = 0; word < now.entries.size(); ++word) now.entries[word] = (trace_ << 24) + word;
    for (uint32_t word = 0; word < now.words.size(); ++word) now.words[word] = (trace_ << 24) + 0x800000u + word;
    uint8_t* mapped = nullptr;
    upload_->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
    std::memcpy(mapped, now.words.data(), now.words.size() * 4);
    if (entries != 0) std::memcpy(mapped + WORDS_BYTES, now.entries.data(), now.entries.size() * 4);
    upload_->Unmap(0, nullptr);
    data_.CopyWords(list_.Get(), 0, upload_.Get(), 0, RECORDS);
    if (entries != 0) {
      ID3D12Resource* const room = data_.StoredBuffers()[HitMaterialData::STORED_ENTRIES].second;
      Barrier(room, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
      list_->CopyBufferRegion(room, uint64_t{capacity_} * 2 * HitMaterialData::ENTRY_BYTES, upload_.Get(), WORDS_BYTES, now.entries.size() * 4);
      Barrier(room, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }
    data_.WriteFrame(list_.Get(), slot_, half_, {static_cast<float>(trace_), 0.f, 0.f}, 0.f, nullptr, false);
    Barrier(last_.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list_->CopyResource(readback_.Get(), last_.Get());
    Barrier(last_.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    if (!Run()) return false;

    bool same = true;
    if (answered) {
      const uint32_t* kept = nullptr;
      readback_->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint32_t**>(&kept)));
      const auto camera = static_cast<float>(trace_ - 1);
      same = kept[0] == before_.entries_first && std::memcmp(&kept[1], &camera, sizeof(camera)) == 0 && kept[HIT_LAST_MOVING_FIRST / 4] == before_.moving_first
             && (before_.entries.empty() || std::memcmp(kept + (HIT_LAST_ENTRIES / 4), before_.entries.data(), before_.entries.size() * 4) == 0);
      for (const auto& [first, count] : RANGES) {
        same = same && std::memcmp(kept + (HIT_LAST_WORDS / 4) + (first * 2), before_.words.data() + (first * 2), size_t{count} * 8) == 0;
      }
      readback_->Unmap(0, nullptr);
    }
    if (!taken || no_blend || answered != stands || !same) {
      std::printf("  trace %u: surfaces %s, last frame's %s (wanted: %s), its copy %s\n", trace_, (taken && !no_blend) ? "taken" : "REFUSED", answered ? "stand" : "are gone",
                  stands ? "stand" : "gone", same ? "right" : "WRONG");
    }
    before_ = std::move(now);
    half_ = 1 - half_;
    slot_ = (slot_ + 1) % HitMaterialData::SLOTS;
    return taken && !no_blend && answered == stands && same;
  }
  void NewMaterials() { ++shared_->rt_material_generation; }
  // The add-on's buffers under a new number; these have no handles, so they do not open.
  void NewValues() {
    ++shared_->rt_values_generation;
    data_.OpenShared(*shared_, [] { return true; });
  }
  // A moving blend's places: two, apart.
  [[nodiscard]] bool BlendsInTurns() const {
    const auto blends = data_.Keep().blends;
    uint32_t firsts = 0;
    std::array<uint32_t, 2> places = {UINT32_MAX, UINT32_MAX};
    for (const auto& [record, turn, place] : blends) {
      if (record == 0xFFFF0000u && turn < 2) {
        places[turn] = place;
        ++firsts;
      }
    }
    return firsts == 2 && places[0] != places[1];
  }
  [[nodiscard]] uint32_t Capacity() const { return capacity_; }
  // What the debug layer said.
  [[nodiscard]] bool Quiet() const {
    if (!messages_) return true;
    bool quiet = true;
    for (UINT64 index = 0; index < messages_->GetNumStoredMessages(); ++index) {
      SIZE_T bytes = 0;
      messages_->GetMessage(index, nullptr, &bytes);
      std::vector<uint8_t> room(bytes);
      auto* const message = reinterpret_cast<D3D12_MESSAGE*>(room.data());
      messages_->GetMessage(index, message, &bytes);
      if (message->Severity > D3D12_MESSAGE_SEVERITY_ERROR) continue;
      quiet = false;
      std::printf("  D3D12: %s\n", message->pDescription);
    }
    return quiet;
  }

 private:
  static constexpr uint32_t RECORDS = 4096;
  static constexpr uint32_t CAPACITY = 64;
  static constexpr std::array<std::array<uint32_t, 2>, 2> RANGES = {std::array{0u, 700u}, std::array{2000u, 96u}};
  static constexpr uint64_t WORDS_BYTES = uint64_t{RECORDS} * HitMaterialData::WORD_BYTES;
  static constexpr uint64_t UPLOAD_BYTES = WORDS_BYTES + (uint64_t{HitMaterialData::MOVING_ENTRIES} * HitMaterialData::ENTRY_BYTES);
  struct Written {
    uint32_t entries_first = 0;
    uint32_t moving_first = 0;
    std::vector<uint32_t> entries;
    std::vector<uint32_t> words;
  };

  ComPtr<ID3D12Resource> Buffer(uint64_t bytes, D3D12_HEAP_TYPE type, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state) const {
    const D3D12_HEAP_PROPERTIES heap = {.Type = type};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
    ComPtr<ID3D12Resource> made;
    device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(made.GetAddressOf()));
    return made;
  }
  void Barrier(ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) const {
    const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION, .Transition = {.pResource = resource, .StateBefore = before, .StateAfter = after}};
    list_->ResourceBarrier(1, &barrier);
  }
  bool Run() {
    if (FAILED(list_->Close())) return false;
    ID3D12CommandList* const lists[] = {list_.Get()};
    queue_->ExecuteCommandLists(1, lists);
    queue_->Signal(fence_.Get(), ++value_);
    fence_->SetEventOnCompletion(value_, nullptr);  // waits by itself
    return SUCCEEDED(device_->GetDeviceRemovedReason()) && SUCCEEDED(allocator_->Reset()) && SUCCEEDED(list_->Reset(allocator_.Get(), nullptr));
  }

  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12InfoQueue> messages_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<ID3D12CommandAllocator> allocator_;
  ComPtr<ID3D12GraphicsCommandList> list_;
  ComPtr<ID3D12Fence> fence_;
  ComPtr<ID3D12DescriptorHeap> heap_;
  ComPtr<ID3D12Resource> last_;
  ComPtr<ID3D12Resource> upload_;
  ComPtr<ID3D12Resource> readback_;
  std::vector<HitMaterialData::Room> let_go_;
  std::shared_ptr<const bridge::RtMaterial[]> materials_;
  std::unique_ptr<bridge::Shared> shared_ = std::make_unique<bridge::Shared>();
  HitMaterialData data_;
  Written before_;
  uint64_t value_ = 0;
  uint32_t capacity_ = 0;
  uint32_t half_ = 0;
  uint32_t trace_ = 0;
  size_t slot_ = 0;
};

void OnCard() {
  Card card;
  if (!card.Create()) {
    Check(false, "the graphics card and the tables");
    return;
  }
  Check(card.Trace({{0, 30}, {30, 300}}, false), "the first trace has none before it");
  Check(card.Trace({{330, 60}}, true), "the next one's values behind them: they stand, copied as written");
  Check(card.Trace({{390, 3}, {393, 30}}, true) && card.Trace({{423, 90}}, true), "and so on, the halves and slots in turns");
  Check(card.BlendsInTurns(), "a moving blend has two places in turns");
  Check(card.Trace({{0, 30}, {440, 3}}, false), "a draw over the last one's values: gone");
  Check(card.Trace({{600, 30}}, true), "they stand again a trace later");
  Check(card.Trace({}, true) && card.Trace({{0, 30}}, true), "a trace without materials keeps the last one's, and leaves its own none");
  Check(card.UseRoom(card.Capacity() * 2) && card.Trace({{300, 30}}, false) && card.Trace({{600, 30}}, true), "a larger room: gone for one trace");
  card.NewMaterials();
  Check(card.Trace({{900, 30}}, false) && card.Trace({{0, 30}}, true), "new numbers of the materials: gone for one trace");
  card.NewValues();
  Check(card.Trace({{300, 30}}, false) && card.Trace({{600, 30}}, true), "new buffers of the add-on's: gone for one trace");
  card.LetGo();
  Check(card.Make(card.Capacity()) && card.Trace({{900, 30}}, false) && card.Trace({{0, 30}}, true), "Hit Materials off and on: gone for one trace");
  Check(card.Quiet(), "D3D12's debug layer has nothing to say");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 2 && std::string_view(argv[1]) == "card") {
    OnCard();
  } else {
    Plain();
  }
  std::printf("%d FAIL\n", failures);
  return failures != 0 ? 1 : 0;
}
