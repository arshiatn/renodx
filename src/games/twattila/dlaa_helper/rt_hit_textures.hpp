/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The hit materials' textures in the helper (R-2386, d_hit_materials_1220.md W2): one D3D12 texture per game texture that
// holds only its resident mips [Remix's form: RX rtx_texture.h:55-73], its mips by Remix's sampler feedback, policy and budget
// (remix/rtx_texture_streaming.*, unchanged), its bytes through the add-on's pages (../hit_texture_pages.hpp). A hit reads a
// texture by its id through the table (rt_hit_textures.hlsli); the row changes on the GPU, in the list that made the new
// texture whole, and what it named before is freed once the GPU is past the last list that could read it. The memory under
// them comes in Remix's chunks, made and let go of by a thread of their own.
#pragma once

#include <windows.h>

#include <d3d12.h>
#include <dxgi1_6.h>
#include <intrin.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "../hit_textures.h"
#include "./remix/rtx_texture_streaming.h"

namespace twattila::dlaa_helper {

#ifdef RENODX_TW_TEST_HIT_TEXTURES
// The faults the two-process test plants (test/tw_hit_textures), each of which it must catch.
enum class HitTextureFault : uint32_t {
  NONE,
  FREED_AT_ONCE,
  DESCRIPTOR_AT_ONCE,
  INDEX_BEFORE_COPY,
  CUT_IN_RECORD_ONLY,
  LARGER_OF_OLD_AND_NEW,
  GAME_LEFT_OUT,
  ROWS_KEPT_AT_RESTART,
  VALUE_OF_THE_LIST_THAT_TOOK,
  CUTS_NOT_COUNTED,
  PAGES_NOT_OPENED,
  NO_MEMORY_AT_FIRST,
  HEAPS_KEPT,
  NO_ALIASING_BARRIER,  // only where the lists are never run
  ANY_REQUESTS_LIST,
  SHARED_TWICE,
  OTHERS_LEFT_OUT,
  SPARE_LEFT_OUT,
  WINDOWS_LEFT_OUT,
  CARD_ALWAYS_ASKED,
  ROOM_LEFT_OUT,
  ROOM_AFTER_HALF,
};
// Milliseconds of a scope, handed to `done`.
template <typename Done>
struct HitTextureTimer {
  Done done;
  LARGE_INTEGER start = {};
  explicit HitTextureTimer(Done given) : done(std::move(given)) { QueryPerformanceCounter(&start); }
  HitTextureTimer(const HitTextureTimer&) = delete;
  HitTextureTimer& operator=(const HitTextureTimer&) = delete;
  ~HitTextureTimer() {
    LARGE_INTEGER end = {};
    LARGE_INTEGER frequency = {};
    QueryPerformanceCounter(&end);
    QueryPerformanceFrequency(&frequency);
    done(static_cast<float>(static_cast<double>(end.QuadPart - start.QuadPart) * 1000. / static_cast<double>(frequency.QuadPart)));
  }
};
#endif

class HitTextures {
 public:
  static constexpr uint32_t VIEWS = 65536;             // [RX rtx_bindless_resource_manager.h:46]
  static constexpr uint32_t DESCRIPTORS = 2 + VIEWS;  // the places in the caller's heap: the table's, the feedback's, the textures'
  // rt_hit_textures.hlsli's registers in one descriptor table of the caller's root signature, set at `first_descriptor`: one
  // DWORD (the helper's root signature has 61 of its 64 in use, so no root descriptors).
  static constexpr std::array<D3D12_DESCRIPTOR_RANGE, 3> RANGES = {{
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1, .RegisterSpace = 10, .OffsetInDescriptorsFromTableStart = 0},
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 1, .RegisterSpace = 10, .OffsetInDescriptorsFromTableStart = 1},
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = UINT_MAX, .RegisterSpace = 11, .OffsetInDescriptorsFromTableStart = 2},
  }};

  HitTextures() = default;
  HitTextures(const HitTextures&) = delete;
  HitTextures& operator=(const HitTextures&) = delete;
  ~HitTextures() {
    if (block_ != nullptr) {
      UnmapViewOfFile(block_);
      CloseHandle(mapping_);
    }
  }

  // The table's and the feedback's views in the caller's heap, empty ones before Open: every row reads as nothing there. The first
  // texture's place holds an empty view for good: what a row without a texture names, so a read of it gives 0 [NV: RTX Remix
  // rtx_bindless_resource_manager.cpp:63, :67: a dummy view where there is no texture].
  void MakeViews(ID3D12Device* device, ID3D12DescriptorHeap* heap, uint32_t first_descriptor) {
    heap_ = heap;
    first_descriptor_ = first_descriptor;
    descriptor_size_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    const D3D12_SHADER_RESOURCE_VIEW_DESC table_view = {.ViewDimension = D3D12_SRV_DIMENSION_BUFFER, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                        .Buffer = {.NumElements = HIT_TEXTURE_COUNT + 1u, .StructureByteStride = sizeof(HitTextureEntry)}};
    device->CreateShaderResourceView(table_.Get(), &table_view, Descriptor(0));
    const D3D12_UNORDERED_ACCESS_VIEW_DESC feedback_view = {.ViewDimension = D3D12_UAV_DIMENSION_BUFFER,
                                                            .Buffer = {.NumElements = static_cast<UINT>(FEEDBACK_BYTES / sizeof(UINT)), .StructureByteStride = sizeof(UINT)}};
    device->CreateUnorderedAccessView(feedback_.Get(), nullptr, &feedback_view, Descriptor(1));
    constexpr D3D12_SHADER_RESOURCE_VIEW_DESC NO_TEXTURE = {.Format = DXGI_FORMAT_R8_UNORM, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                            .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
    device->CreateShaderResourceView(nullptr, &NO_TEXTURE, Descriptor(2));
  }

  // `heap`: the shader-visible heap the traces bind; this takes DESCRIPTORS places from `first_descriptor` on (RANGES). False:
  // no block (an add-on without it), or its buffers and first heaps not made yet; asked again with a later request. The add-on
  // sends nothing before it is true. `wait`: for the caller's queue, once, before the views are written: the lists before this one read the
  // empty ones, and a descriptor may not change under a list that may read it [MS: ResourceBinding.md "Restrictions on Changing State Pointed
  // to by Descriptor Tables"; NV: Donut ApplicationBase.cpp:135 waits for the device before another scene's textures come]. False: the wait failed.
  template <typename Wait>
  bool Open(ID3D12Device* device, IDXGIAdapter3* adapter, uint32_t game_process, ID3D12DescriptorHeap* heap, uint32_t first_descriptor, const Wait& wait) {
    if (block_ != nullptr) return true;
    HANDLE mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, hit_textures::BlockName(game_process).c_str());
    if (mapping == nullptr) return false;
    auto* block = static_cast<hit_textures::Block*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, 0));
    const auto not_yet = [&] {
      if (block != nullptr) {
        UnmapViewOfFile(block);
      }
      CloseHandle(mapping);
      return false;
    };
    if (block == nullptr || block->version != hit_textures::BLOCK_VERSION || block->bytes != sizeof(hit_textures::Block)) return not_yet();
    if (!worker_.joinable()) {
      device_ = device;
      adapter_ = adapter;
      game_process_ = game_process;
      DXGI_ADAPTER_DESC desc = {};
      if (FAILED(adapter_->GetDesc(&desc))) return not_yet();
#ifdef RENODX_TW_TEST_HIT_TEXTURES
      if (test_card_ != 0) {
        desc.DedicatedVideoMemory = test_card_;
      }
#endif
      for (uint32_t kind = 0; kind < POOLS; ++kind) {
        uint64_t& bytes = pools_[kind].chunk_bytes;
        bytes = CHUNK_BYTES[kind];
#ifdef RENODX_TW_TEST_HIT_TEXTURES
        if (kind == POOL_LARGE && test_large_chunk_ != 0) {
          bytes = test_large_chunk_;
        }
#endif
        while (bytes * CHUNKS_ON_A_CARD > desc.DedicatedVideoMemory && bytes > SMALL_POOL_BYTES) bytes /= 2;
        pools_[kind].spare_bytes = bytes / SPARE_PARTS[kind];
      }
      // Everything the kernel gives memory for, on a thread of its own [NV: RTXTS FeedbackManager.cpp:469 "should ideally be called
      // asynchronously"; Remix makes and frees its chunks on the thread that allocates, dxvk_memory.cpp:658-661, :833]: here that
      // thread answers the game's frame, and one chunk of 320 MiB took 5 to 17 ms to make and up to 16 to let go of
      // (test/tw_hit_textures, cell memory, beside other jobs).
      worker_ = std::jthread([this](const std::stop_token& stop) {
        const auto open = [this] {
          while (readbacks_.size() < READBACKS) {
            if (!AddReadback()) return false;
          }
          return MakeBuffer(TABLE_BYTES, D3D12_RESOURCE_FLAG_NONE, &table_) && MakeBuffer(FEEDBACK_BYTES, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, &feedback_)
                 && MakeBuffer(FEEDBACK_BYTES, D3D12_RESOURCE_FLAG_NONE, &zeros_) && MakeBuffer(TRANSIT_BYTES, D3D12_RESOURCE_FLAG_NONE, &transit_);
        };
        std::unique_lock lock(worker_mutex_, std::defer_lock);
        while (!open()) {  // no memory now
          lock.lock();
          worker_wakes_.wait_for(lock, stop, std::chrono::seconds(1), [] { return false; });
          lock.unlock();
          if (stop.stop_requested()) return;
        }
        lock.lock();
        buffers_there_ = true;
        while (worker_wakes_.wait(lock, stop, [this] { return !orders_.empty() || !let_go_.empty() || page_order_; }) && !stop.stop_requested()) {
#ifdef RENODX_TW_TEST_HIT_TEXTURES
          test_worker_busy_ = true;
#endif
          auto let_go = std::exchange(let_go_, {});
          const auto orders = std::exchange(orders_, {});
          const auto page_order = std::exchange(page_order_, {});
          lock.unlock();
          if (page_order) {
            PageSet set = {.serial = page_order->serial};
            for (uint32_t kind = 0; kind < hit_textures::PAGE_KINDS; ++kind) {
              if ((page_order->kinds & (1u << kind)) == 0) continue;
#ifdef RENODX_TW_TEST_HIT_TEXTURES
              if (fault_ == HitTextureFault::PAGES_NOT_OPENED) continue;
#endif
              HANDLE handle = nullptr;
              if (FAILED(device_->OpenSharedHandleByName(hit_textures::PageName(game_process_, set.serial, kind).c_str(), GENERIC_ALL, &handle))) continue;
              // Null where it fails: the probes tell, or the add-on goes on with the pages it has.
              if (SUCCEEDED(device_->OpenSharedHandle(handle, IID_PPV_ARGS(set.pages[kind].GetAddressOf())))) {
                set.kinds |= 1u << kind;
              }
              CloseHandle(handle);
            }
            lock.lock();
            opened_pages_ = std::move(set);
            lock.unlock();
          }
          {
#ifdef RENODX_TW_TEST_HIT_TEXTURES
            const HitTextureTimer timer([this](float ms) {
              const std::scoped_lock test_lock(worker_mutex_);
              test_heap_let_go_ms_ = std::max(test_heap_let_go_ms_, ms);
            });
#endif
            let_go.clear();  // before more is taken
          }
          std::vector<std::pair<HeapOrder, ComPtr<ID3D12Heap>>> made;
          for (const HeapOrder& order : orders) {
#ifdef RENODX_TW_TEST_HIT_TEXTURES
            const HitTextureTimer timer([this](float ms) {
              const std::scoped_lock test_lock(worker_mutex_);
              test_heap_ms_.push_back(ms);
            });
#endif
            ComPtr<ID3D12Heap> heap;
            for (uint32_t halved = 0; halved < CHUNK_TRIES && !heap && (order.bytes >> halved) >= order.least; ++halved) {
              const D3D12_HEAP_DESC heap_desc = {.SizeInBytes = order.bytes >> halved, .Properties = {.Type = D3D12_HEAP_TYPE_DEFAULT},
                                                 .Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES | D3D12_HEAP_FLAG_CREATE_NOT_ZEROED};
              device_->CreateHeap(&heap_desc, IID_PPV_ARGS(heap.ReleaseAndGetAddressOf()));  // null where it fails
            }
            if (heap) {
              heap->SetName(L"materials' heap");
            }
            made.emplace_back(order, std::move(heap));
          }
          lock.lock();
          std::ranges::move(made, std::back_inserter(made_));
#ifdef RENODX_TW_TEST_HIT_TEXTURES
          test_worker_busy_ = false;
          test_worker_rests_.notify_all();
#endif
        }
      });
    }
    {
      const std::scoped_lock lock(worker_mutex_);
      if (!buffers_there_) return not_yet();
    }
    fixed_bytes_ = TABLE_BYTES + (2 * FEEDBACK_BYTES) + TRANSIT_BYTES;
    TakeHeaps();
    bool heaps_there = true;
    for (uint32_t kind = 0; kind < POOLS; ++kind) {
      if (pools_[kind].heaps.empty()) {
        AskForHeap(kind, 0);
        heaps_there = false;
      }
    }
    if (!heaps_there) return not_yet();
    if (!wait()) return not_yet();
    MakeViews(device, heap, first_descriptor);
    D3D12_FEATURE_DATA_D3D12_OPTIONS8 options = {};
    unaligned_blocks_ = SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS8, &options, sizeof(options))) && options.UnalignedBlockTexturesSupported;
    QueryPerformanceFrequency(&frequency_);
    QueryPerformanceCounter(&started_);
    mapping_ = mapping;
    block_ = block;
    // Another number than the last manager's: the add-on sends everything again.
    session_ = block->to_addon.session + 1;
    block->to_addon = {};
    block->to_addon.unaligned_blocks = (unaligned_blocks_ ? 1u : 0u);
    block->to_addon.session = session_;
    return true;
  }

  // The add-on's list that `request` (dlaa_bridge Shared::value) carries into `list`, before its traces, in EVERY list that reads hits: a
  // frame's later requests carry none and take nothing, but they read the rows as well, so what is let go of waits for them too.
  // `value`: what the owner's fence reaches with `list`; `completed`: what it has reached. A `list` that does not run after this needs
  // NotRun.
  void Record(ID3D12GraphicsCommandList2* list, uint64_t value, uint64_t completed, uint64_t request) {
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    if (fault_ != HitTextureFault::VALUE_OF_THE_LIST_THAT_TOOK) {
      value_ = value;
    }
#else
    value_ = value;
#endif
    if (block_ == nullptr) return;
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    test_change_ms_ = 0;
#endif
    completed_ = completed;
    TakeHeaps();
    Retire(completed);
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    for (const Pool& pool : pools_) {
      const auto idle = std::ranges::count_if(pool.heaps, [&](const auto& heap) { return heap->Empty() && (heap->used || !pool.waiting); });
      test_idle_heaps_ = std::max(test_idle_heaps_, static_cast<uint32_t>(idle));
    }
#endif
    ReadProbes(completed);
    auto& input = block_->to_helper;
    // Only its own request's, and once: another one's pages are not waited for by this list, and one looked at may be written over.
    bool carries = std::atomic_ref(input.value).load(std::memory_order_acquire) == request && std::exchange(request_, request) != request;
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    carries = carries || fault_ == HitTextureFault::ANY_REQUESTS_LIST;
#endif
    if (carries && input.epoch != epoch_) {
      epoch_ = input.epoch;
      Restart();
    }
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    const bool reset_now = fault_ != HitTextureFault::ROWS_KEPT_AT_RESTART || input.session == session_;
#else
    constexpr bool reset_now = true;
#endif
    if (reset_now && std::exchange(rows_reset_, false)) {
#ifdef RENODX_TW_TEST_HIT_TEXTURES
      test_rows_.clear();
#endif
      // Before anything else, also where this list takes nothing of the add-on's: from here on no trace names what Restart
      // retired.
      auto barrier = Barrier(table_.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
      list->ResourceBarrier(1, &barrier);
      list->CopyBufferRegion(table_.Get(), 0, zeros_.Get(), 0, TABLE_BYTES);
      std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
      list->ResourceBarrier(1, &barrier);
    }
    if (!carries) return;
    auto& output = block_->to_addon;
    const auto looked = [&] { std::atomic_ref(output.looked).store(input.serial, std::memory_order_release); };
    if (input.session != session_ || input.serial == taken_) return looked();
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    value_ = value;  // VALUE_OF_THE_LIST_THAT_TOOK's place for it: before the pages, which the test's guard does not know
#endif
    if (!OpenPages(input)) return looked();
    taken_ = input.serial;
    copies_.clear();
    moves_.clear();
    rows_.clear();
    barriers_.clear();

    const bool sampled = ReadFeedback(completed);
    Define(input);
    Receive(input);
    Budget(input.game_bytes);
    if (sampled) {
      Decide();
    }
    Change();
    // None ahead that would be let go of at once: this is the test DropEmptyHeaps makes, with every new chunk in it.
    uint64_t ahead = 0;
    for (const Pool& pool : pools_) ahead += (pool.asked ? pool.chunk_bytes : 0);
    for (uint32_t kind = 0; kind < POOLS; ++kind) {
      const Pool& pool = pools_[kind];
      if (!materials_ || !pool.ahead || pool.asked || pool.free_bytes >= pool.spare_bytes || ShortWith(ahead + pool.chunk_bytes)) continue;
      AskForHeap(kind, 0);
      ahead += pool.chunk_bytes;
    }
    RecordFeedback(list);
    RecordCopies(list);
    RecordProbes(list);

    output.want_count = static_cast<uint32_t>(std::min<size_t>(wants_.size(), hit_textures::MAX_WANTS));
    std::copy_n(wants_.begin(), output.want_count, output.wants.begin());
    wants_.erase(wants_.begin(), wants_.begin() + output.want_count);
    output.forgotten_count = 0;
    for (; output.forgotten_count < hit_textures::MAX_FORGOTTEN && !forgotten_.empty(); forgotten_.pop_front()) {
      output.forgotten[output.forgotten_count++] = forgotten_.front();
    }
    output.probe_done = probe_done_;
    output.probe_passed = probe_passed_;
    output.next_open = next_open_;
    output.textures = resident_count_;
    output.budget_bytes = lasting_budget_;
    output.used_bytes = Used();
    output.missing_samples = missing_samples_;
    output.serial = taken_;
    looked();
  }

  // The list signalled with `value` did not run (its Close failed). Where it had this class's newest Record, nothing is known of
  // what the textures hold, so all of it comes again; for a request that made no list, or one without a Record, nothing changes.
  void NotRun(uint64_t value) {
    if (value == value_) {
      Restart();
    }
  }

  [[nodiscard]] bool Live() const { return block_ != nullptr && taken_ != 0; }
  // What the budget pays beside the textures and this class's own (the terrain's levels: W8).
  void SetOtherBytes(uint64_t bytes) { other_bytes_ = bytes; }
  // What is to stay free of the textures: `room`, the frame's own memory that is still to come [RX rtx_texture_manager.cpp:1653-1661], and
  // `beside`, what stays free until it has come.
  void SetRoomKept(uint64_t room, uint64_t beside) {
    room_kept_ = room;
    beside_kept_ = beside;
  }
  // `ask`: the bytes free on the card at that moment, whoever has the rest; nullopt where nobody says. Before the first Record.
  void SetCardFree(std::function<std::optional<uint64_t>()> ask) { card_free_ = std::move(ask); }
  // The longest side of the largest mip any of them keeps, 0: no limit. Masks keep all theirs (canDemote). Before the first Record.
  void SetLargestSide(uint32_t texels) { largest_side_ = texels; }
  // The size of the game's textures this process has open: Windows counts them in both.
  void SetSharedBytes(uint64_t bytes) { shared_bytes_ = bytes; }
  // What the budget is held against: the textures' own bytes [RX rtx_texture_manager.cpp:1652-1661 usedByCategory: what is
  // assigned, not the chunks it lies in], a texture's old and new one while both live, and the buffers and pages.
  [[nodiscard]] uint64_t Used() const {
    uint64_t used = fixed_bytes_ + other_bytes_ + stored_bytes_;
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    if (fault_ == HitTextureFault::LARGER_OF_OLD_AND_NEW) {
      used -= retired_bytes_;
      for (const Texture& texture : textures_) {
        if (texture.load.resource) used -= std::min(texture.now.bytes, texture.load.bytes);
      }
    }
#endif
    return used;
  }
  // What a bake reads of `id` in a list this class has recorded into (Record): the texture as it is in that list, with all of its
  // mips and nothing of it on its way; null: not yet. Asked again in the list that dispatches the bake: the memory of an older
  // texture is another's once the fence has passed (Retire), which a ComPtr does not stop.
  struct WholeTexture {
    ID3D12Resource* resource = nullptr;
    DXGI_FORMAT view = DXGI_FORMAT_UNKNOWN;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t version = 0;
  };
#if __has_include("rt_recorder_build.h")  // as rt_d3d12.hpp's RENODX_RECORDER
  // The player's masks: a recording holds the textures themselves, no add-on sends pages.
  bool OpenPlayed(ID3D12Device* device, ID3D12DescriptorHeap* heap, uint32_t first_descriptor) {
    device_ = device;
    if (!MakeBuffer(TABLE_BYTES, D3D12_RESOURCE_FLAG_NONE, &table_) || !MakeBuffer(FEEDBACK_BYTES, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, &feedback_)) return false;
    MakeViews(device, heap, first_descriptor);
    return true;
  }
  // `id` is `texture` from here on in `list`: of a `width` x `height` one with `mips` mips those from `first_mip` on, readable by a
  // compute shader. A texture put in once keeps its view, and it stays with this class.
  struct Played {
    uint32_t id = HIT_TEXTURE_NONE;
    DXGI_FORMAT view = DXGI_FORMAT_UNKNOWN;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t mips = 0;
    uint32_t first_mip = 0;
    ComPtr<ID3D12Resource> texture;
  };
  void Put(ID3D12GraphicsCommandList2* list, std::span<const Played> played) {
    rows_.clear();
    for (const Played& put : played) {
      if (put.id >= textures_.size()) {
        textures_.resize(size_t{put.id} + 1);
      }
      Texture& texture = textures_[put.id];
      if (texture.now.resource == put.texture) continue;
      const auto [entry, added] = played_views_.try_emplace(put.texture.Get(), next_descriptor_);
      if (added) {
        const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = put.view, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                      .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                      .Texture2D = {.MipLevels = put.texture->GetDesc().MipLevels}};
        device_->CreateShaderResourceView(put.texture.Get(), &view, Descriptor(2 + next_descriptor_++));
      }
      texture.width = put.width;
      texture.height = put.height;
      texture.mips = put.mips;
      texture.view = put.view;
      texture.now = {.resource = put.texture, .descriptor = entry->second, .first = put.first_mip};
      ++texture.version;
      SetRow(put.id);
    }
    WriteRows(list);
  }
  // What a recording needs of the texture `id` (null: nothing of it is there): Played's fields.
  [[nodiscard]] Played Recorded(uint32_t id) const {
    if (id < hit_textures::FIRST_ID || id >= textures_.size() || !textures_[id].now.resource) return {};
    const Texture& texture = textures_[id];
    return {.id = id, .view = texture.view, .width = texture.width, .height = texture.height, .mips = texture.mips, .first_mip = texture.now.first,
            .texture = texture.now.resource};
  }
  [[nodiscard]] uint32_t Count() const { return static_cast<uint32_t>(textures_.size()); }
  [[nodiscard]] uint32_t ContentVersion(uint32_t id) const { return id < textures_.size() ? textures_[id].version : 0; }
#endif
  [[nodiscard]] WholeTexture Whole(uint32_t id) const {
    if (id < hit_textures::FIRST_ID || id >= textures_.size()) return {};
    const Texture& texture = textures_[id];
    if (!texture.now.resource || texture.now.first != 0 || texture.load.resource || texture.awaited) return {};
    return {.resource = texture.now.resource.Get(), .view = texture.view, .width = texture.width, .height = texture.height, .version = texture.version};
  }

  // What is really taken on the card: the heaps whole, so also the room in them that no texture has now.
  [[nodiscard]] uint64_t HeldBytes() const { return fixed_bytes_ + other_bytes_ + heaps_bytes_; }
  [[nodiscard]] uint64_t BudgetBytes() const { return budget_; }
  // Opacity sources held below their mip 0 because the budget has no room (one log line, once a change: the owner's).
  [[nodiscard]] uint32_t ShortOpacitySources() const { return short_tops_; }

#ifdef RENODX_TW_TEST_HIT_TEXTURES
  HitTextureFault fault_ = HitTextureFault::NONE;
  uint64_t test_budget_ = 0;                // 0: the card's
  uint64_t test_card_ = 0;                  // 0: this one's
  uint64_t test_large_chunk_ = 0;           // 0: CHUNK_BYTES'; before the first Open
  uint32_t test_failed_makes_ = 0;          // NO_MEMORY_AT_FIRST: so many so far
  uint32_t test_freed_in_flight_ = 0;       // frees before the fence passed the last list that may read them
  std::vector<float> test_make_ms_;         // each texture made and let go of, on the frame's path
  std::vector<float> test_let_go_ms_;
  float test_change_ms_ = 0;                // both, in this Record
  std::vector<float> test_heap_ms_;         // each heap made, on the worker (worker_mutex_)
  uint32_t test_no_room_ = 0;               // textures that waited for a heap
  uint32_t test_heaps_let_go_ = 0;
  uint32_t test_idle_heaps_ = 0;            // the most empty chunks of a kind that no texture waits for
  std::vector<ID3D12Resource*> test_unnamed_places_;  // made since the last aliasing barrier
  uint32_t test_unaliased_ = 0;             // textures whose first copy was recorded without one
  float test_heap_let_go_ms_ = 0;           // the longest, on the worker (worker_mutex_)
  // A guard: the descriptors in the table's rows as the last list leaves them, and the last list whose trace could read each.
  // What Retire would free against it is counted and kept, so that no fault of this class reaches the card.
  std::vector<uint32_t> test_rows_;
  std::map<uint32_t, uint64_t> test_named_;
  void TestTraced(uint64_t value) {
    for (const uint32_t descriptor : test_rows_) {
      if (descriptor != UINT32_MAX) test_named_[descriptor] = value;
    }
  }
  // Until the worker did all it was asked so far, so that the same calls always find the same: no test's result hangs on how
  // long a heap took.
  bool test_worker_busy_ = false;           // (worker_mutex_)
  std::condition_variable test_worker_rests_;
  void TestWorkerIdle() {
    if (!worker_.joinable()) return;
    std::unique_lock lock(worker_mutex_);
    // Awake at first (most of its work is short), then asleep, so that a full PC lets the worker run.
    for (uint32_t tries = 0; !buffers_there_ || !orders_.empty() || !let_go_.empty() || page_order_ || test_worker_busy_; ++tries) {
      if (tries < 2000) {
        lock.unlock();
        std::this_thread::yield();
        lock.lock();
      } else {
        test_worker_rests_.wait_for(lock, std::chrono::milliseconds(5));
      }
    }
  }
  std::optional<double> test_seconds_;      // the policy's clock
  bool test_targets_ = false;               // each id's first mip from test_first_mip_ in place of the policy's
  std::vector<uint8_t> test_first_mip_;
  [[nodiscard]] uint32_t TestCount() const { return static_cast<uint32_t>(textures_.size()); }
  [[nodiscard]] bool TestResident(uint32_t id) const { return id < textures_.size() && textures_[id].now.resource; }
  [[nodiscard]] uint32_t TestFirst(uint32_t id) const { return textures_[id].now.first; }
  [[nodiscard]] uint32_t TestMips(uint32_t id) const { return textures_[id].mips; }
  [[nodiscard]] ID3D12Resource* TestResource(uint32_t id) const { return textures_[id].now.resource.Get(); }
  [[nodiscard]] uint32_t TestRequested(uint32_t id) const { return textures_[id].mips - policy_.m_texturesByStamp[id].requestedMips; }
  [[nodiscard]] bool TestSettled() const {
    return std::ranges::none_of(textures_, [](const Texture& texture) { return texture.load.resource != nullptr; });
  }
  // How many heaps the worker made, and the longest milliseconds of making one and of letting go.
  [[nodiscard]] std::tuple<uint32_t, float, float> TestHeapsMade() {
    const std::scoped_lock lock(worker_mutex_);
    return {static_cast<uint32_t>(test_heap_ms_.size()), test_heap_ms_.empty() ? 0.f : std::ranges::max(test_heap_ms_), test_heap_let_go_ms_};
  }
  [[nodiscard]] uint64_t TestCountHeld() const {
    uint64_t bytes = fixed_bytes_ + other_bytes_;
    for (const Pool& pool : pools_) {
      for (const auto& heap : pool.heaps) bytes += heap->heap->GetDesc().SizeInBytes;
    }
    return bytes;
  }
  // The bytes of what is alive, asked of D3D12 again and summed (not this class's own sums).
  [[nodiscard]] uint64_t TestCountAlive() const {
    if (block_ == nullptr) return fixed_bytes_;  // not open yet
    uint64_t bytes = TABLE_BYTES + (2 * FEEDBACK_BYTES) + TRANSIT_BYTES + other_bytes_;
    const auto add = [&](ID3D12Resource* resource) {
      const D3D12_RESOURCE_DESC desc = resource->GetDesc();
      bytes += device_->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
    };
    for (const auto& page : pages_) {
      if (page) add(page.Get());
    }
    for (const Texture& texture : textures_) {
      if (texture.now.resource) add(texture.now.resource.Get());
      if (texture.load.resource) add(texture.load.resource.Get());
    }
    for (const Stored& stored : retired_) {
      if (stored.heap != nullptr) add(stored.resource.Get());
    }
    return bytes;
  }
#endif

 private:
  template <typename T>
  using ComPtr = Microsoft::WRL::ComPtr<T>;
  using PageKind = hit_textures::PageKind;

  static constexpr uint64_t TABLE_BYTES = uint64_t{HIT_TEXTURE_COUNT + 1u} * sizeof(HitTextureEntry);
  static constexpr uint64_t FEEDBACK_BYTES = uint64_t{HIT_TEXTURE_COUNT + 1u} * HIT_TEXTURE_FEEDBACK_LEVELS * sizeof(uint32_t);
  static constexpr uint64_t TRANSIT_BYTES = 16ull << 20;  // between a page and the textures: the largest page whole
  static_assert(std::ranges::all_of(hit_textures::PAGES, [](const hit_textures::PageShape& page) { return uint64_t{page.width} * page.height * page.unit_bytes <= TRANSIT_BYTES; }));
  static constexpr uint64_t UNIT = D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT;  // 4 KiB, a place's smallest step in a heap
  static constexpr uint32_t READBACKS = 6;  // made ahead; more if more lists than that are in flight
  // The textures' memory: Remix's chunks [RX dxvk_memory.cpp:617-684 tryAllocFromType], one kind for textures up to 256 KiB
  // [RX dxvk_memory.h:390; .cpp:449-455 DxvkMemoryFlag::Small] and one for the rest, a texture as large as a chunk in a heap of
  // its own [RX :635-648]. The large ones are as large as RTXTS's, whose heaps hold streamed textures alone as these do [NV: RTXTS
  // src/main.cpp:813, 1024 tiles; D3D12MA's own default for placed textures is the same, D3D12MemAlloc.cpp:147]: Remix's 320 MiB
  // [RX dxvk_options.cpp:64] are shared with everything else it has on the card.
  enum PoolKind : uint32_t { POOL_LARGE, POOL_SMALL, POOLS };
  static constexpr std::array<uint64_t, POOLS> CHUNK_BYTES = {64ull << 20, 16ull << 20};  // the small ones' [RX dxvk_memory.cpp:862-865]
  static constexpr uint64_t SMALL_POOL_BYTES = 256ull << 10;
  static constexpr uint64_t CHUNKS_ON_A_CARD = 15;  // smaller chunks on a card that holds fewer [RX dxvk_memory.cpp:877-880]
  static constexpr uint32_t CHUNK_TRIES = 6;        // half as large each time there is no memory [RX dxvk_memory.cpp:666]
  // While the hits' materials stream, the next chunk is asked for when less than this is free, but none while memory is short: more than
  // the pages bring in a list. Another thread makes it (Open), so it has to be asked for before [NV: Advanced API Performance, Memory and
  // Resources; RTXTS FeedbackManager.cpp:469 asks for that thread, but makes it in the frame that finds no room, as Remix does]. The
  // cut-outs' masks alone come once, at a scene's start: theirs is asked for by the texture that finds no room (Make), so no chunk of
  // them stands empty.
  static constexpr std::array<uint64_t, POOLS> SPARE_PARTS = {2, 1};  // of a chunk
  // [OURS OP-364: Remix has 8 for its own materials (RX rtx_texture_manager.cpp:56); the game's rigid ones read up to 13 others.]
  static constexpr uint32_t RELATED_PER_TEXTURE = 16;
  static constexpr uint32_t MAX_LOADS = 16;  // [RX rtx_texture_streaming.cpp:42 kMaxLoadsInLoader]

  struct Heap {
    ComPtr<ID3D12Heap> heap;
    uint32_t units = 0;
    std::map<uint32_t, uint32_t> free;  // first unit -> units
    bool own = false;                   // for one texture as large as a chunk or larger
    bool used = false;
    [[nodiscard]] bool Empty() const { return free.size() == 1 && free.begin()->second == units; }
  };
  struct Waiting {
    uint32_t id = HIT_TEXTURE_NONE;
    uint32_t first = 0;  // what the heap is for: the texture from this mip on
    uint64_t bytes = 0;
  };
  struct Pool {
    uint64_t chunk_bytes = 0;
    uint64_t spare_bytes = 0;
    std::vector<std::unique_ptr<Heap>> heaps;
    uint64_t free_bytes = 0;  // in its chunks
    bool asked = false;       // one is being made
    // Whether a chunk may be asked for before a texture needs it. Not after one came smaller or not at all, or went without a
    // texture ever in it: the next one is a texture's own asking (Make) [RX dxvk_memory.cpp:651-674, the only way there], and
    // one that comes whole allows it again.
    bool ahead = true;
    // The texture the heap on its way is for, until it has its place. In Remix both come in one call, so no chunk is ever let go
    // of before its first texture is in it [RX dxvk_memory.cpp:651-674; :816-834 only a texture's end asks whether a chunk
    // goes]. Here the heap comes with a later list: it stays for that texture, whose change counts as begun from the asking.
    std::optional<Waiting> waiting;
  };
  struct HeapOrder {
    uint32_t kind = 0;
    uint64_t bytes = 0;
    uint64_t least = 0;
  };
  struct PageSet {
    uint32_t serial = 0;
    uint32_t kinds = 0;  // bits 1 << PageKind: asked for; those that are open
    std::array<ComPtr<ID3D12Resource>, hit_textures::PAGE_KINDS> pages;
  };
  struct Stored {
    ComPtr<ID3D12Resource> resource;
    uint64_t bytes = 0;
    Heap* heap = nullptr;  // none: memory of its own (a page, a probe's buffer)
    uint32_t unit = 0;
    uint32_t units = 0;
    uint32_t descriptor = UINT32_MAX;
    uint32_t first = 0;  // of the game texture's mips
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COPY_DEST;
    uint64_t value = 0;  // retired: the last list that may read it
  };
  struct Texture {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t mips = 0;  // 0: no such id
    uint32_t minimum_first = 0;
    PageKind kind = hit_textures::PAGE_KINDS;
    DXGI_FORMAT typeless = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT view = DXGI_FORMAT_UNKNOWN;
    bool keep_top = false;
    bool every_mip = false;  // DEFINE_EVERY_MIP
    bool released = false;
    Stored now;
    uint32_t version = 0;
    // The one it is to become: its mips from `load.first` on, those `now` holds copied from it where the version is the same.
    Stored load;
    uint32_t load_version = 0;
    std::array<uint64_t, dxvk::kTexStreamMaxMips> missing_parts = {};  // a bit for each part of a mip, bit 0 for a whole one
    uint64_t cut_value = 0;  // the list of its last cut: until the fence passes it, the larger texture is on the card too
    bool awaited = false;    // its bytes were asked for again: they come at the size asked, which stays until then
  };
  struct Copy {
    PageKind kind;
    ID3D12Resource* to;
    uint32_t mip;                   // of `to`
    std::array<uint32_t, 2> from;   // units of the page
    std::array<uint32_t, 2> place;  // units of the mip
    hit_textures::Box size;
  };
  struct Move {
    ID3D12Resource* from;
    uint32_t from_mip;
    ID3D12Resource* to;
    uint32_t to_mip;
    uint32_t mips;
  };
  struct Readback {
    ComPtr<ID3D12Resource> buffer;
    const uint32_t* data = nullptr;
    uint64_t value = 0;  // 0: free
    uint32_t count = 0;
  };
  struct Probe {
    uint32_t kind = 0;
    bool decoded = false;  // of route (b)
    uint64_t value = 0;
    ComPtr<ID3D12Resource> buffer;
    std::array<D3D12_PLACED_SUBRESOURCE_FOOTPRINT, hit_textures::PROBE_MIPS> places = {};
  };

  bool MakeBuffer(uint64_t bytes, D3D12_RESOURCE_FLAGS flags, ComPtr<ID3D12Resource>* buffer, D3D12_HEAP_TYPE type = D3D12_HEAP_TYPE_DEFAULT) {
    const D3D12_HEAP_PROPERTIES heap = {.Type = type};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
    const D3D12_RESOURCE_STATES state = (type == D3D12_HEAP_TYPE_READBACK) ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COMMON;
    // Zeroed memory (HEAP_FLAG_NONE): the table's rows and `zeros_` rely on it.
    if (FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(buffer->ReleaseAndGetAddressOf())))) return false;
    (*buffer)->SetName(L"materials' buffer");
    return true;
  }

  bool AddReadback() {
    Readback made;
    void* data = nullptr;
    if (!MakeBuffer(FEEDBACK_BYTES, D3D12_RESOURCE_FLAG_NONE, &made.buffer, D3D12_HEAP_TYPE_READBACK) || FAILED(made.buffer->Map(0, nullptr, &data))) return false;
    made.data = static_cast<const uint32_t*>(data);
    readbacks_.push_back(std::move(made));
    return true;
  }

  // A heap from the worker: a chunk that takes a texture of `bytes` (0: any), or one of that texture's own.
  void AskForHeap(uint32_t kind, uint64_t bytes) {
    if (std::exchange(pools_[kind].asked, true)) return;
    {
      const std::scoped_lock lock(worker_mutex_);
      orders_.push_back({.kind = kind, .bytes = std::max(bytes, pools_[kind].chunk_bytes), .least = bytes});
    }
    worker_wakes_.notify_one();
  }

  // Four fifths of the card are taken with `more` on it [RX dxvk_memory.cpp:902-913 shouldFreeEmptyChunks] [OURS OP-133: Remix counts
  // what its own allocator holds (:912), which in the game's process is the game's textures too; here the game's use is another
  // process's, so all that is taken on the card is counted: Budget].
  [[nodiscard]] bool ShortWith(uint64_t more) const { return card_used_ + more > card_limit_; }

  // Empty chunks go to the worker: all but one of each kind, and that one too where `more` would leave memory short
  // [RX dxvk_memory.cpp:884-900 shouldFreeChunk; :638-641, :658-661 before more is taken].
  void DropEmptyHeaps(uint64_t more) {
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    if (fault_ == HitTextureFault::HEAPS_KEPT) return;
#endif
    std::vector<ComPtr<ID3D12Pageable>> let_go;
    for (Pool& pool : pools_) {
      auto empty = std::ranges::count_if(pool.heaps, [](const auto& heap) { return heap->Empty() && !heap->own; });
      std::erase_if(pool.heaps, [&](const auto& heap) {
        if (!heap->Empty() || (!heap->used && pool.waiting)) return false;
        const uint64_t bytes = heap->units * UNIT;
        if (!heap->own) {
          if (empty == 1 && !ShortWith(more)) return false;
          --empty;
          pool.free_bytes -= bytes;
        }
        pool.ahead = pool.ahead && heap->used;
        heaps_bytes_ -= bytes;
        let_go.push_back(heap->heap);
#ifdef RENODX_TW_TEST_HIT_TEXTURES
        ++test_heaps_let_go_;
#endif
        return true;
      });
    }
    if (let_go.empty()) return;
    {
      const std::scoped_lock lock(worker_mutex_);
      std::ranges::move(let_go, std::back_inserter(let_go_));
    }
    worker_wakes_.notify_one();
  }

  void TakeHeaps() {
    std::vector<std::pair<HeapOrder, ComPtr<ID3D12Heap>>> made;
    {
      const std::scoped_lock lock(worker_mutex_);
      made.swap(made_);
    }
    for (auto& [order, heap] : made) {
      Pool& pool = pools_[order.kind];
      pool.asked = false;
      pool.ahead = heap && heap->GetDesc().SizeInBytes >= order.bytes;
      if (!heap) continue;  // no memory: asked for again while it is needed
      const uint64_t bytes = heap->GetDesc().SizeInBytes;
      const auto units = static_cast<uint32_t>(bytes / UNIT);
      const bool own = order.least >= pool.chunk_bytes;
      heaps_bytes_ += bytes;
      pool.free_bytes += (own ? 0 : bytes);
      pool.heaps.push_back(std::make_unique<Heap>(Heap{.heap = std::move(heap), .units = units, .free = {{0u, units}}, .own = own}));
    }
  }

  D3D12_CPU_DESCRIPTOR_HANDLE Descriptor(uint32_t index) const {
    D3D12_CPU_DESCRIPTOR_HANDLE place = heap_->GetCPUDescriptorHandleForHeapStart();
    place.ptr += SIZE_T{first_descriptor_ + index} * descriptor_size_;
    return place;
  }

  static D3D12_RESOURCE_DESC Describe(const Texture& texture, uint32_t first) {
    return {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = hit_textures::Side(texture.width, first), .Height = hit_textures::Side(texture.height, first),
            .DepthOrArraySize = 1, .MipLevels = static_cast<UINT16>(texture.mips - first), .Format = texture.typeless, .SampleDesc = {.Count = 1}};
  }

  // What a texture from mip `first` on takes on the card.
  uint64_t BytesFrom(const Texture& texture, uint32_t first) {
    const auto key = std::tuple(texture.typeless, hit_textures::Side(texture.width, first), hit_textures::Side(texture.height, first), texture.mips - first);
    if (const auto found = sizes_.find(key); found != sizes_.end()) return found->second;
    D3D12_RESOURCE_DESC desc = Describe(texture, first);
    desc.Alignment = UNIT;
    D3D12_RESOURCE_ALLOCATION_INFO info = device_->GetResourceAllocationInfo(0, 1, &desc);
    if (info.Alignment != UNIT || info.SizeInBytes >= D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT) {
      desc.Alignment = 0;
      info = device_->GetResourceAllocationInfo(0, 1, &desc);
    }
    return sizes_.emplace(key, info.SizeInBytes).first->second;
  }
  static bool IsSmall(uint64_t bytes) { return bytes < D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT; }

  // Whether a heap is on its way for this texture, or just came.
  [[nodiscard]] bool Waits(uint32_t id) const {
    return std::ranges::any_of(pools_, [id](const Pool& pool) { return pool.waiting && pool.waiting->id == id; });
  }

  // The texture `id` from mip `first` on, empty and in COPY_DEST, with a view of its own, in a place of a heap that is there.
  // False: not now (no heap has room: one is on its way), the caller asks again with a later list.
  bool Make(uint32_t id, uint32_t first, Stored* stored) {
    const Texture& texture = textures_[id];
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    const HitTextureTimer timer([this, stored](float ms) {
      if (stored->resource) {
        test_make_ms_.push_back(ms);
      }
      test_change_ms_ += ms;
    });
    constexpr uint32_t FAILED_MAKES = 40;
    if (fault_ == HitTextureFault::NO_MEMORY_AT_FIRST && probe_done_ != 0 && test_failed_makes_ < FAILED_MAKES) {
      ++test_failed_makes_;
      return false;
    }
#endif
    if (free_descriptors_.empty() && next_descriptor_ == VIEWS) return false;
    Stored made = {.bytes = BytesFrom(texture, first), .first = first};
    D3D12_RESOURCE_DESC desc = Describe(texture, first);
    desc.Alignment = (IsSmall(made.bytes) ? UNIT : D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT);
    const auto alignment = static_cast<uint32_t>(desc.Alignment / UNIT);
    const uint32_t kind = (made.bytes <= SMALL_POOL_BYTES ? POOL_SMALL : POOL_LARGE);
    Pool& pool = pools_[kind];
    made.units = static_cast<uint32_t>(made.bytes / UNIT);
    // The first heap whose slice of just this size, else its longest one, takes it [RX dxvk_memory.cpp:265-311, :652-653].
    for (const auto& heap : pool.heaps) {
      if (heap->own != (made.bytes >= pool.chunk_bytes)) continue;
      auto slice = std::ranges::find_if(heap->free, [&](const auto& range) { return range.second == made.units; });
      if (slice == heap->free.end()) {
        slice = std::ranges::max_element(heap->free, {}, [](const auto& range) { return range.second; });
      }
      if (slice == heap->free.end()) continue;
      const auto [first_unit, count] = *slice;
      const uint32_t unit = (first_unit + alignment - 1) / alignment * alignment;
      if (unit + made.units > first_unit + count) continue;
      if (FAILED(device_->CreatePlacedResource(heap->heap.Get(), unit * UNIT, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(made.resource.GetAddressOf())))) {
        return false;
      }
      made.resource->SetName(L"materials' texture");
      heap->free.erase(slice);
      if (unit != first_unit) {
        heap->free.emplace(first_unit, unit - first_unit);
      }
      if (unit + made.units != first_unit + count) {
        heap->free.emplace(unit + made.units, first_unit + count - unit - made.units);
      }
      heap->used = true;
      pool.free_bytes -= (heap->own ? 0 : made.bytes);
      made.heap = heap.get();
      made.unit = unit;
      break;
    }
    if (made.heap == nullptr) {
#ifdef RENODX_TW_TEST_HIT_TEXTURES
      ++test_no_room_;
#endif
      if (!pool.waiting || pool.waiting->id == id) {
        pool.waiting = {.id = id, .first = first, .bytes = made.bytes};
      }
      if (!pool.asked) {
        DropEmptyHeaps(std::max(made.bytes, pool.chunk_bytes));
        AskForHeap(kind, made.bytes);
      }
      return false;
    }
    for (Pool& each : pools_) {
      if (each.waiting && each.waiting->id == id) {
        each.waiting.reset();
      }
    }
    stored_bytes_ += made.bytes;
    placed_ = true;
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    test_unnamed_places_.push_back(made.resource.Get());
#endif
    if (free_descriptors_.empty()) {
      made.descriptor = next_descriptor_++;
    } else {
      made.descriptor = free_descriptors_.front();
      free_descriptors_.pop_front();
    }
    const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = texture.view, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                  .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = desc.MipLevels}};
    device_->CreateShaderResourceView(made.resource.Get(), &view, Descriptor(2 + made.descriptor));
    *stored = std::move(made);
    return true;
  }

  // `stored` lives until the fence passes this list: the traces before it may read it, this list may copy from it.
  void RetireStored(Stored* stored) {
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    if (fault_ == HitTextureFault::DESCRIPTOR_AT_ONCE) {
      free_descriptors_.push_front(std::exchange(stored->descriptor, UINT32_MAX));
    }
#endif
    stored->value = value_;
    retired_bytes_ += stored->bytes;
    retired_.push_back(std::exchange(*stored, {}));
  }

  void RetireBoth(Texture* texture) {
    if (texture->load.resource) {
      RetireStored(&texture->load);
    }
    if (texture->now.resource) {
      RetireStored(&texture->now);
      --resident_count_;
    }
  }

  // What the texture is to hold and what it has: with `newest` false none of its bytes as they are now.
  void Ask(uint32_t id, bool newest) {
    Texture& texture = textures_[id];
    texture.awaited = !newest && !texture.released;
    const uint32_t held = (texture.now.resource ? texture.now.first : texture.minimum_first);
    wants_.push_back({.id = id, .first_mip = static_cast<uint16_t>(texture.load.resource ? texture.load.first : held),
                      .held_first = static_cast<uint16_t>((newest && texture.now.resource) ? held : texture.mips)});
  }

  // A load whose bytes do not come any more, or are for a size that is not wanted: the add-on hears what is held without it,
  // else it takes the promised mips for held ones and the next load of this texture waits for bytes nobody sends.
  void DropLoad(uint32_t id) {
    Texture& texture = textures_[id];
    RetireStored(&texture.load);
    Ask(id, texture.load_version == texture.version);
  }

  // A change that is on its way: new bytes awaited, or a cut whose larger texture the card may still read.
  [[nodiscard]] bool Changing(const Texture& texture) const {
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    if (fault_ == HitTextureFault::CUTS_NOT_COUNTED) return texture.load.resource != nullptr;
#endif
    return texture.load.resource || texture.awaited || texture.cut_value > completed_;
  }

  // Nothing is known of what the textures hold: all of it comes again.
  void Restart() {
    if (block_ == nullptr) return;
    for (Texture& texture : textures_) RetireBoth(&texture);
    textures_.clear();
    policy_ = {};
    related_.clear();
    wants_.clear();
    for (Readback& readback : readbacks_) readback.count = 0;  // its samples are of the ids before
    for (Pool& pool : pools_) pool.waiting.reset();
    ForgetProbes();
    forgotten_.clear();
    rows_reset_ = true;
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    if (fault_ != HitTextureFault::ROWS_KEPT_AT_RESTART) {
      test_rows_.clear();  // the next list clears the table before its trace
    }
#endif
    block_->to_addon.session = ++session_;
  }

  // No probe has an answer: of ids that are gone, or of another route's pages (RGBA8 and R8 are probed on both).
  void ForgetProbes() {
    probes_wanted_.clear();
    for (Probe& probe : probes_) retired_.push_back({.resource = std::move(probe.buffer), .value = probe.value});  // a list may still write it
    probes_.clear();
    probe_done_ = probe_passed_ = 0;
  }

  // The places of what no list can read any more go back to their heaps; empty heaps, and memory that was no place, to the
  // worker.
  void Retire(uint64_t completed) {
    std::vector<ComPtr<ID3D12Pageable>> let_go;
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    // FREED_AT_ONCE: counted as it would be freed, and kept all the same: the GPU's next read of really freed memory is a page
    // fault, and the device loss after it may reach other programs on the card.
    if (fault_ == HitTextureFault::FREED_AT_ONCE) {
      test_freed_in_flight_ += static_cast<uint32_t>(std::ranges::count_if(retired_, [&](const Stored& stored) { return stored.value > completed; }));
    }
#endif
    std::erase_if(retired_, [&](Stored& stored) {
      if (stored.value > completed) return false;
#ifdef RENODX_TW_TEST_HIT_TEXTURES
      if (const auto named = test_named_.find(stored.descriptor);
          std::ranges::find(test_rows_, stored.descriptor) != test_rows_.end() || (named != test_named_.end() && named->second > completed)) {
        if (stored.descriptor != UINT32_MAX) {
          ++test_freed_in_flight_;
          return false;
        }
      }
#endif
      if (stored.heap == nullptr) {
        let_go.push_back(std::move(stored.resource));
        return true;
      }
#ifdef RENODX_TW_TEST_HIT_TEXTURES
      const HitTextureTimer timer([this](float ms) {
        test_let_go_ms_.push_back(ms);
        test_change_ms_ += ms;
      });
#endif
      free_descriptors_.push_back(stored.descriptor);
      stored.resource.Reset();
      stored_bytes_ -= stored.bytes;
      retired_bytes_ -= stored.bytes;
      auto& free = stored.heap->free;
      uint32_t first = stored.unit;
      uint32_t units = stored.units;
      if (!stored.heap->own) {
        pools_[units * UNIT <= SMALL_POOL_BYTES ? POOL_SMALL : POOL_LARGE].free_bytes += units * UNIT;
      }
      if (const auto next = free.find(first + units); next != free.end()) {
        units += next->second;
        free.erase(next);
      }
      if (const auto after = free.lower_bound(first); after != free.begin()) {
        if (const auto before = std::prev(after); before->first + before->second == first) {
          first = before->first;
          units += before->second;
        }
      }
      free[first] = units;
      return true;
    });

    // Empty chunks last, so that those in use fill up first [RX dxvk_memory.cpp:823-833].
    for (Pool& pool : pools_) std::ranges::stable_partition(pool.heaps, [](const auto& heap) { return !heap->Empty(); });
    DropEmptyHeaps(0);
    if (let_go.empty()) return;
    {
      const std::scoped_lock lock(worker_mutex_);
      std::ranges::move(let_go, std::back_inserter(let_go_));
    }
    worker_wakes_.notify_one();
  }

  // The add-on's pages, opened by the worker (up to 4 ms). False: not yet; this list is not taken, so the add-on sends it again. The set that
  // is to follow is opened meanwhile: the list that comes with it finds it here (`next_open`).
  bool OpenPages(const hit_textures::ToHelper& input) {
    const bool there = input.pages_serial == pages_serial_;
    PageSet order = {.serial = input.next_serial, .kinds = input.next_kinds};
    if (!there) {
      order = {.serial = input.pages_serial};
      for (uint32_t kind = 0; kind < hit_textures::PAGE_KINDS; ++kind) order.kinds |= (hit_textures::OnRoute(kind, input.route) ? 1u << kind : 0u);
    }
    std::optional<PageSet> opened;
    bool ordered = false;
    {
      const std::scoped_lock lock(worker_mutex_);
      if (opened_pages_ && opened_pages_->serial != order.serial) {
        // Opened for a change that does not come (the add-on wants other kinds since, or could not make them): no list read them.
        for (auto& page : opened_pages_->pages) {
          if (page) {
            let_go_.push_back(std::move(page));
          }
        }
        opened_pages_.reset();
        ordered = true;
      }
      const bool is_open = opened_pages_.has_value();
      next_open_ = (there && is_open && opened_pages_->kinds == order.kinds) ? order.serial : 0;
      if (!there && is_open) {
        opened = std::exchange(opened_pages_, {});
      } else if (order.serial != 0 && std::exchange(pages_asked_, order.serial) != order.serial) {
        page_order_ = std::move(order);
        ordered = true;
      }
    }
    if (ordered) {
      worker_wakes_.notify_one();
    }
    if (there || !opened) return there;
    pages_serial_ = opened->serial;
    ForgetProbes();
    for (uint32_t kind = 0; kind < hit_textures::PAGE_KINDS; ++kind) {
      if (pages_[kind]) {
        retired_.push_back({.resource = std::move(pages_[kind]), .value = value_});  // the lists before this one read it
        fixed_bytes_ -= page_bytes_[kind];
      }
      pages_[kind] = std::move(opened->pages[kind]);
      if (pages_[kind]) {
        const D3D12_RESOURCE_DESC desc = pages_[kind]->GetDesc();
        page_bytes_[kind] = device_->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
        fixed_bytes_ += page_bytes_[kind];
      }
    }
    return true;
  }

  // The newest samples the GPU is done with, summed from the finest level [RX rtx_texture_manager.cpp:1359-1410
  // decodeLevelSums]. False: none since the last ones.
  bool ReadFeedback(uint64_t completed) {
    Readback* newest = nullptr;
    for (Readback& readback : readbacks_) {
      if (readback.value == 0 || readback.value > completed) continue;
      if (newest == nullptr || newest->value < readback.value) {
        if (newest != nullptr) {
          newest->value = 0;
        }
        newest = &readback;
      } else {
        readback.value = 0;
      }
    }
    if (newest == nullptr) return false;
    level_sums_.assign(textures_.size() * HIT_TEXTURE_FEEDBACK_LEVELS, 0u);
    missing_samples_ = newest->data[0];
    const uint32_t count = std::min<uint32_t>(newest->count, static_cast<uint32_t>(textures_.size()));
    for (uint32_t id = 1; id < count; ++id) {
      const uint32_t* samples = newest->data + (size_t{id} * HIT_TEXTURE_FEEDBACK_LEVELS);
      std::array<uint32_t, HIT_TEXTURE_FEEDBACK_LEVELS> sums = {};
      uint32_t sum = 0;
      for (uint32_t level = 0; level < HIT_TEXTURE_FEEDBACK_LEVELS; ++level) {
        sum += samples[level];
        sums[level] = sum;
      }
      if (sum == 0) continue;
      const auto merge = [&](uint32_t into) {
        if (into == HIT_TEXTURE_NONE || into >= textures_.size()) return;
        for (uint32_t level = 0; level < HIT_TEXTURE_FEEDBACK_LEVELS; ++level) {
          uint32_t& merged = level_sums_[(size_t{into} * HIT_TEXTURE_FEEDBACK_LEVELS) + level];
          merged = std::max(merged, sums[level]);
        }
      };
      merge(id);
      std::ranges::for_each(related_[id], merge);
    }
    newest->value = 0;
    return true;
  }

  void Define(const hit_textures::ToHelper& input) {
    for (const auto& define : std::span(input.defines).first(std::min(input.define_count, hit_textures::MAX_DEFINES))) {
      if (define.id == HIT_TEXTURE_NONE || define.id > HIT_TEXTURE_COUNT || define.mips == 0 || define.mips > dxvk::kTexStreamMaxMips) continue;
      if (define.id >= textures_.size()) {
        textures_.resize(define.id + 1);
        policy_.m_texturesByStamp.resize(define.id + 1);
        related_.resize(std::max<size_t>(related_.size(), define.id + 1));
      }
      Texture& texture = textures_[define.id];
      if (input.route == hit_textures::ROUTE_DECODED && texture.kind == hit_textures::PAGE_DECODED_R8 && (define.flags & hit_textures::DEFINE_ONE_CHANNEL) == 0) {
        // One of its roles reads more than one channel now: from nothing, its first mips come with this list.
        RetireBoth(&texture);
        texture = {};
        SetRow(define.id);
      }
      texture.released = false;
      // Opaque at first and a cut-out later: from then on it keeps its mip 0 [RX rtx_texture_manager.cpp:932-934].
      texture.keep_top = texture.keep_top || (define.flags & hit_textures::DEFINE_KEEP_TOP) != 0;
      texture.every_mip = texture.every_mip || (define.flags & hit_textures::DEFINE_EVERY_MIP) != 0;
      if (texture.mips != 0) continue;  // drawn again after its release, or in another role: its copy is still here
      const auto view = static_cast<DXGI_FORMAT>(define.view_format);
      texture.width = define.size & 0xFFFFu;
      texture.height = define.size >> 16u;
      texture.mips = define.mips;
      if (input.route != hit_textures::ROUTE_DECODED) {
        const auto family = hit_textures::FamilyOf(view);
        texture.kind = family.kind;
        texture.typeless = family.typeless;
        texture.view = (view == DXGI_FORMAT_A8_UNORM ? DXGI_FORMAT_R8_UNORM : view);
      } else if ((define.flags & hit_textures::DEFINE_ONE_CHANNEL) != 0) {
        texture.kind = hit_textures::PAGE_DECODED_R8;
        texture.typeless = DXGI_FORMAT_R8_TYPELESS;
        texture.view = DXGI_FORMAT_R8_UNORM;
      } else {
        texture.kind = hit_textures::PAGE_DECODED_RGBA8;
        texture.typeless = DXGI_FORMAT_R8G8B8A8_TYPELESS;
        texture.view = (hit_textures::IsSrgb(view) ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM);
      }
      if (texture.kind == hit_textures::PAGE_KINDS) {
        texture = {};
        continue;
      }
      texture.minimum_first = hit_textures::FirstOfMinimum(texture.width, texture.height, texture.mips, hit_textures::PAGES[texture.kind].unit_texels, unaligned_blocks_);
      if (define.id < hit_textures::FIRST_ID) continue;  // the probes: not the policy's
      auto& record = policy_.m_texturesByStamp[define.id] = {};
      record.maxExtent = std::max(texture.width, texture.height);
      record.mipLevels = static_cast<uint8_t>(texture.mips);
      record.loaderMinMips = static_cast<uint8_t>(texture.mips - texture.minimum_first);
      for (uint32_t mips = 1; mips <= texture.mips; ++mips) {
        record.bytesForMips[mips] = BytesFrom(texture, std::min(texture.mips - mips, texture.minimum_first));
      }
    }
    for (const auto& [sampled, related] : std::span(input.relations).first(std::min(input.relation_count, hit_textures::MAX_RELATIONS))) {
      if (sampled == related || std::max(sampled, related) > HIT_TEXTURE_COUNT) continue;
      if (sampled >= related_.size()) {
        related_.resize(sampled + 1);  // its texture comes later (the list with both was not taken, and this goes first)
      }
      auto& list = related_[sampled];
      if (std::ranges::find(list, related) != list.end()) continue;
      if (const auto free = std::ranges::find(list, HIT_TEXTURE_NONE); free != list.end()) {
        *free = related;
      }
    }
    for (const uint32_t id : std::span(input.releases).first(std::min(input.release_count, hit_textures::MAX_RELEASES))) {
      if (id >= textures_.size() || textures_[id].mips == 0) {
        forgotten_.push_back(id);  // never seen here
        continue;
      }
      textures_[id].released = true;
      textures_[id].awaited = false;
      if (textures_[id].load.resource) {
        DropLoad(id);
      }
    }
  }

  void StartLoad(Texture* texture, uint32_t version) {
    texture->load_version = version;
    const auto& shape = hit_textures::PAGES[texture->kind];
    for (uint32_t mip = texture->load.first; mip < texture->mips; ++mip) {
      const auto units = hit_textures::MipUnits(texture->width, texture->height, mip, shape.unit_texels);
      const uint32_t parts = hit_textures::Units(units.width, shape.width) * hit_textures::Units(units.height, shape.height);
      texture->missing_parts[mip] = UINT64_MAX >> (64u - parts);  // at most 64: 16384 x 16384 texels in pages of 4 Mi texels
    }
  }

  void SetRow(uint32_t id) {
    const Texture& texture = textures_[id];
    rows_.insert_or_assign(id, (texture.now.resource ? HitTextureEntry{.descriptor = texture.now.descriptor, .first_mip = texture.now.first, .mips = texture.mips,
                                                                       .size = texture.width | (texture.height << 16u)}
                                                     : HitTextureEntry{}));
  }

  // The add-on's bytes: which texture each run goes into. A whole update at the size held is written over the texture itself
  // (the queue's order: every trace before it is done, every one after it waits for the barrier) and needs no memory.
  void Receive(const hit_textures::ToHelper& input) {
    touched_.clear();
    std::vector<uint32_t> lost;  // whose bytes had no place here: they go again, whole, at the size wanted now
    for (const auto& run : std::span(input.runs).first(std::min(input.run_count, hit_textures::MAX_RUNS))) {
      if (run.id >= textures_.size() || run.mips == 0 || uint32_t{run.first_mip} + run.mips > textures_[run.id].mips) continue;
      Texture& texture = textures_[run.id];
      if (!pages_[texture.kind] || run.first_mip < run.target_first) continue;
      if (run.id < hit_textures::FIRST_ID && (probe_done_ & (1u << (run.id - 1))) != 0) continue;  // answered: sent once more beside another kind's
      const bool at_size = texture.now.resource && run.target_first == texture.now.first;
      const bool in_place = at_size && run.whole_update != 0;
      if (in_place) {
        texture.version = run.version;
        Transition(&texture.now, D3D12_RESOURCE_STATE_COPY_DEST);
        if (texture.load.resource && texture.load.first == texture.now.first) {
          RetireStored(&texture.load);  // an older change of these bytes that takes more lists: its others do not come any more
        }
      } else {
        if (at_size && run.version == texture.version) continue;  // there already: the rest of a texture sent whole again
        const bool for_load = texture.load.resource && run.target_first == texture.load.first;
        if (!for_load && !at_size && (texture.load.resource || texture.now.resource)) {
          // Written before the add-on read that another size is wanted.
          if (!texture.now.resource || run.version != texture.version) {
            lost.push_back(run.id);
          }
          continue;
        }
        if (texture.load.resource && !for_load) {
          DropLoad(run.id);  // it stays at this size, else its bytes and that load never meet
        }
        // Without a load: a texture's first mips, or a change of its bytes that takes more than one list.
        if (!texture.load.resource) {
          if (!Make(run.id, run.target_first, &texture.load)) {
            lost.push_back(run.id);
            continue;
          }
          StartLoad(&texture, run.version);
        } else if (texture.load_version != run.version) {
          StartLoad(&texture, run.version);
        }
      }
      touched_.push_back(run.id);
      texture.awaited = false;
      const Stored& into = (in_place ? texture.now : texture.load);
      const uint32_t unit_texels = hit_textures::PAGES[texture.kind].unit_texels;
      for (uint32_t mip = run.first_mip; mip < uint32_t{run.first_mip} + run.mips; ++mip) {
        std::array<uint32_t, 2> place = {};
        hit_textures::RunBox(texture.width, texture.height, run.first_mip, run.mips, unit_texels, mip, &place);
        const auto size = (run.part_width != 0) ? hit_textures::Box{run.part_width, run.part_height}
                                                : hit_textures::MipUnits(texture.width, texture.height, mip, unit_texels);
        copies_.push_back({texture.kind, into.resource.Get(), mip - into.first, {run.page_x + place[0], run.page_y + place[1]}, {run.part_x, run.part_y}, size});
        if (!in_place) {
          // By its place, so that a part that comes twice (its first list was lost) stands for no other one.
          const auto& shape = hit_textures::PAGES[texture.kind];
          const uint32_t across = hit_textures::Units(hit_textures::MipUnits(texture.width, texture.height, mip, unit_texels).width, shape.width);
          texture.missing_parts[mip] &= ~(1ull << (((run.part_y / shape.height) * across) + (run.part_x / shape.width)));
        }
      }
    }
    for (std::vector<uint32_t>* ids : {&touched_, &lost}) {
      std::ranges::sort(*ids);
      const auto repeated = std::ranges::unique(*ids);
      ids->erase(repeated.begin(), repeated.end());
    }
    for (const uint32_t id : lost) Ask(id, false);
    for (const uint32_t id : touched_) {
      Texture& texture = textures_[id];
      if (!texture.load.resource) continue;
      // `now` gives its mips where the bytes are the same version's; they are not waited for.
      const bool keeps = texture.now.resource && texture.version == texture.load_version && texture.now.first > texture.load.first;
      const auto missing = std::span(texture.missing_parts).subspan(texture.load.first, (keeps ? texture.now.first : texture.mips) - texture.load.first);
      if (std::ranges::any_of(missing, [](uint64_t parts) { return parts != 0; })) continue;
      if (keeps) {
        moves_.push_back({texture.now.resource.Get(), 0, texture.load.resource.Get(), texture.now.first - texture.load.first, texture.mips - texture.now.first});
        Transition(&texture.now, D3D12_RESOURCE_STATE_COPY_SOURCE);
      }
      if (texture.now.resource) {
        RetireStored(&texture.now);
      } else {
        ++resident_count_;
      }
      texture.now = std::exchange(texture.load, {});
      texture.version = texture.load_version;
      if (id < hit_textures::FIRST_ID) {
        probes_wanted_.push_back(id);  // no row: nothing reads it, and it goes again with this list
      } else {
        SetRow(id);
      }
    }
  }

  // Remix's default [RX rtx_texture_manager.cpp:1607-1685; rtx_options.h:1172-1186]: half of (what is free + our own), capped
  // by the card's size, at least 32 MiB; asked in every list, as there before every run of the policy [RX :1461]. Free: what is
  // left of this process's budget by Windows, as there, or on the card, the smaller [OURS OP-133: two processes; Windows gives
  // each its own budget, whatever the other one uses]. The card's own number holds every texture once and the other programs'
  // too; it is asked at most once a second, and until the next answer both processes' own numbers say what changed. Without
  // one: both processes' use, the textures both have open once; other programs are not seen there.
  void Budget(uint64_t game_bytes) {
    constexpr uint64_t MIB = 1ull << 20;
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    if (fault_ == HitTextureFault::GAME_LEFT_OUT) {
      game_bytes = 0;
    }
#endif
    DXGI_ADAPTER_DESC desc = {};
    DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
    if (FAILED(adapter_->GetDesc(&desc)) || FAILED(adapter_->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) return;  // the last one stays
    uint64_t card = desc.DedicatedVideoMemory;
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    if (test_card_ != 0) {
      card = test_card_;
    }
#endif
    // The room in our own heaps is free memory too [RX rtx_texture_manager.cpp:1633-1639 remixFreeMemMib].
    uint64_t spare = heaps_bytes_ - stored_bytes_;
    uint64_t in_both = shared_bytes_;
    for (uint32_t kind = 0; kind < hit_textures::PAGE_KINDS; ++kind) {
      in_both += (pages_[kind] ? page_bytes_[kind] : 0);
    }
    in_both = std::min(game_bytes, in_both);
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    if (fault_ == HitTextureFault::SPARE_LEFT_OUT) {
      spare = 0;
    }
    if (fault_ == HitTextureFault::CARD_ALWAYS_ASKED) {
      card_next_ = {};
    }
    if (fault_ == HitTextureFault::SHARED_TWICE) {
      in_both = 0;
    }
#endif
    const uint64_t both_use = info.CurrentUsage + game_bytes - in_both;
    if (const auto now = std::chrono::steady_clock::now(); card_free_ && now >= card_next_) {
      card_next_ = now + std::chrono::seconds(1);
      const std::optional<uint64_t> on_card = card_free_();
      beside_both_ = (on_card ? std::optional(static_cast<int64_t>(card - std::min(card, *on_card)) - static_cast<int64_t>(both_use)) : std::nullopt);
    }
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    if (fault_ == HitTextureFault::OTHERS_LEFT_OUT) {
      beside_both_.reset();
    }
#endif
    card_used_ = (beside_both_ ? static_cast<uint64_t>(std::clamp<int64_t>(static_cast<int64_t>(both_use) + *beside_both_, 0, static_cast<int64_t>(card))) : both_use);
    uint64_t left_by_windows = info.Budget - std::min(info.Budget, info.CurrentUsage - std::min(info.CurrentUsage, spare));
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    if (fault_ == HitTextureFault::WINDOWS_LEFT_OUT) {
      left_by_windows = UINT64_MAX;
    }
#endif
    const uint64_t left_on_card = card - std::min(card, card_used_ - std::min(card_used_, spare));
    const uint64_t free = std::min(left_by_windows, left_on_card);
    constexpr std::array<std::array<uint64_t, 2>, 6> LIMITS = {{{6, 512}, {8, 1024}, {10, 2048}, {12, 3072}, {16, 4096}, {24, 6144}}};  // GiB, MiB
    const auto limit = std::ranges::find_if(LIMITS, [&](const auto& row) { return card <= ((row[0] * 1024) + 512) * MIB; });
    const auto budget_beside = [&](uint64_t room) {
      uint64_t half = (free - std::min(free, room) + Used()) / 2;  // the room off first [RX :1653-1661, :1675-1679]
#ifdef RENODX_TW_TEST_HIT_TEXTURES
      if (fault_ == HitTextureFault::ROOM_LEFT_OUT || fault_ == HitTextureFault::ROOM_AFTER_HALF) {
        half = (free + Used()) / 2;
      }
      if (fault_ == HitTextureFault::ROOM_AFTER_HALF) {
        half -= std::min(half, room);
      }
#endif
      // An opacity source has all of its mips always, paid before the budget [RX rtx_texture_streaming.h:61; .cpp:352-353 requestAllMips]: never
      // below what they take whole, so that a full card cuts materials, not the holes of leaves and fences.
      return std::max({std::min(half, (limit != LIMITS.end()) ? (*limit)[1] * MIB : card / 4), 32 * MIB, fixed_bytes_ + other_bytes_ + tops_room_});
    };
    budget_ = budget_beside(room_kept_ + beside_kept_);
    lasting_budget_ = budget_beside(room_kept_);
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    if (test_budget_ != 0) {
      budget_ = test_budget_;
      lasting_budget_ = test_budget_;
    }
#endif
    card_limit_ = card / 5 * 4;
  }

  // A record's samples of each of its levels, and its need [RX rtx_texture_manager.cpp:826-863 describeSamples].
  void DescribeSamples(uint32_t id, dxvk::TexStreamTexture* record) const {
    std::ranges::fill(record->samplesUsingLevel, 0u);
    record->sampledNeedMips = 0;
    if ((size_t{id} + 1) * HIT_TEXTURE_FEEDBACK_LEVELS > level_sums_.size()) return;
    const auto sums = std::span(level_sums_).subspan(size_t{id} * HIT_TEXTURE_FEEDBACK_LEVELS, HIT_TEXTURE_FEEDBACK_LEVELS);
    if (sums.back() == 0) return;
    unsigned long extent_log2 = 0;
    _BitScanReverse(&extent_log2, record->maxExtent | 1u);
    const int largest_mip_level = static_cast<int>(HIT_TEXTURE_REFERENCE_SIZE_LOG2) - static_cast<int>(extent_log2);
    for (uint32_t level = 1; level <= record->mipLevels; ++level) {
      const int feedback_level = std::min(largest_mip_level + static_cast<int>(record->mipLevels - level), static_cast<int>(sums.size()) - 1);
      const uint32_t at_or_finer = (feedback_level >= 0) ? sums[feedback_level] : 0u;
      record->samplesUsingLevel[level] = (level == 1) ? sums.back() : at_or_finer;
      if (record->samplesUsingLevel[level] != 0) {
        record->sampledNeedMips = static_cast<uint8_t>(level);
      }
    }
  }

  // Which mips each texture is to have (Remix's policy, whole), from new samples.
  void Decide() {
    uint64_t largest = 0;    // a raise's new texture
    uint64_t kept_tops = 0;  // what the opacity sources still lack
    uint64_t tops = 0;       // what they take whole
    uint64_t least = 0;      // the others' smallest mips, which no cut takes
    uint64_t largest_top = 0;
    largest_cut_ = 0;
    std::vector<uint32_t> gone;  // in their order
    for (uint32_t id = hit_textures::FIRST_ID; id < textures_.size(); ++id) {
      Texture& texture = textures_[id];
      auto& record = policy_.m_texturesByStamp[id];
      if (texture.mips == 0) continue;
      if (texture.released && (!texture.now.resource || texture.now.first >= texture.minimum_first)) {
        // A copy nobody asks for, down to its smallest: it goes, and the id is the add-on's again.
        RetireBoth(&texture);
        texture = {};
        record = {};
        related_[id] = {};
        SetRow(id);
        forgotten_.push_back(id);
        gone.push_back(id);
        continue;
      }
      largest = std::max(largest, record.bytesForMips[record.mipLevels]);
      largest_cut_ = std::max(largest_cut_, record.bytesForMips[record.mipLevels - 1]);
      record.residentMips = static_cast<uint8_t>(texture.now.resource ? texture.mips - texture.now.first : 0);
      record.inScene = !texture.released;
      record.isLoading = Changing(texture);
      record.canDemote = !texture.keep_top || texture.released;
      if (texture.released) {
        record.requestedMips = std::min(record.requestedMips, record.residentMips);  // a raise it had asked for can not come any more
      }
      if (!record.canDemote) {
        kept_tops += record.bytesForMips[record.mipLevels] - record.bytesForMips[record.residentMips];
        tops += record.bytesForMips[record.mipLevels];
        largest_top = std::max(largest_top, record.bytesForMips[record.mipLevels]);
      } else {
        least += record.bytesForMips[record.loaderMinMips];
      }
      DescribeSamples(id, &record);
      // "Without sampler feedback, a texture in the scene needs all its mips: only the budget decides" [RX rtx_texture_manager.cpp:924-929].
      if (texture.every_mip && record.inScene) {
        record.sampledNeedMips = record.mipLevels;
      }
    }
    if (!gone.empty()) {
      for (auto& list : related_) {
        std::ranges::replace_if(list, [&](uint32_t id) { return std::ranges::binary_search(gone, id); }, HIT_TEXTURE_NONE);
      }
    }
    // The policy's textures end one raise and one cut below the budget [OURS: Remix may pass its budget (rtx_options.h
    // :1172-1178), this one may not (W2)]: else a full one lets no raise start any more, whose old texture is still there
    // while its new one loads.
    const uint64_t apart = fixed_bytes_ + other_bytes_ + largest + largest_cut_ + kept_tops;
    // Beside them every other texture's smallest mips, which are paid before the budget too [RX rtx_texture_streaming.cpp:335 minMipsBytes],
    // and one raise and one cut, as above.
    tops_room_ = (tops != 0 ? tops + least + largest_top + largest_cut_ : 0);
    LARGE_INTEGER now = {};
    QueryPerformanceCounter(&now);
    double seconds = static_cast<double>(now.QuadPart - started_.QuadPart) / static_cast<double>(frequency_.QuadPart);
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    seconds = test_seconds_.value_or(seconds);
#endif
    policy_.update(budget_ - std::min(budget_, apart), largest_side_, seconds);
  }

  // The changes that start with this list, new samples or not [OURS: Remix runs its policy every frame; here a list without
  // samples of its own would run it twice on the same ones]. Remix counts the larger of a texture's old and new size and may
  // pass its budget; here both are counted, by their own bytes, and it is not passed (W2, check M2). At most MAX_LOADS on their
  // way at once, the cuts among them until their larger textures are gone. A texture that waits for a heap is one of them, with
  // its bytes, so that nothing that begins after it keeps it out of the heap made for it; the bytes of one whose first ones wait
  // are held too, but it is none of the 16, nor are the others whose first bytes found no room: they have nothing yet, and all
  // of a list's (every new mask is in it) would hold up the cuts that give memory back.
  void Change() {
    auto changes = static_cast<uint32_t>(
        std::ranges::count_if(textures_, [this](const Texture& texture) { return (texture.now.resource || texture.load.resource) && Changing(texture); }));
    for (const Pool& pool : pools_) changes += (pool.waiting && !Changing(textures_[pool.waiting->id])) ? 1u : 0u;
    raises_.clear();
    materials_ = false;
    for (uint32_t id = hit_textures::FIRST_ID; id < textures_.size(); ++id) {
      Texture& texture = textures_[id];
      materials_ = materials_ || (texture.mips != 0 && !texture.keep_top);
      if (!texture.now.resource || std::ranges::binary_search(touched_, id)) continue;
      const uint32_t requested = policy_.m_texturesByStamp[id].requestedMips;
      uint32_t first = (requested != 0 ? std::min(texture.mips - requested, texture.minimum_first) : texture.minimum_first);  // 0: out of the budget
#ifdef RENODX_TW_TEST_HIT_TEXTURES
      if (test_targets_) {
        first = (id < test_first_mip_.size() ? test_first_mip_[id] : texture.now.first);
      }
#endif
      if (texture.load.resource) {
        if (Used() <= budget_ || first <= texture.load.first) continue;
        // The budget fell while it was on its way.
        DropLoad(id);
        changes -= (Changing(texture) ? 0u : 1u);  // a cut of it may still be on its way
      } else if (texture.awaited) {
        continue;  // as Remix leaves a texture that is queued for upload [RX rtx_texture_manager.cpp:1004-1008]
      }
      if (first < texture.now.first) {
        if (!texture.released) {  // the add-on let go of a released one: nobody has its bytes
          raises_.emplace_back(id, first);
        }
      } else if (const bool waited = Waits(id); first > texture.now.first && (waited || changes < MAX_LOADS)) {
        const bool cut = Cut(id, first);
        changes += (!waited && (cut || Waits(id))) ? 1u : 0u;
      }
    }
    // The budget is below what the opacity sources alone take: the largest goes down a mip [OURS: Remix passes its budget]. One
    // whose cut waits for its heap goes on: the change on its way is its own.
    if (Used() > budget_) {
      uint32_t cut_id = HIT_TEXTURE_NONE;
      for (const Pool& pool : pools_) {
        if (!pool.waiting) continue;
        const Texture& texture = textures_[pool.waiting->id];
        if (texture.keep_top && texture.now.resource && !Changing(texture) && pool.waiting->first > texture.now.first) {
          cut_id = pool.waiting->id;
        }
      }
      const bool waited = cut_id != HIT_TEXTURE_NONE;
      if (!waited && changes == 0 && retired_.empty()) {
        for (uint32_t id = hit_textures::FIRST_ID; id < textures_.size(); ++id) {
          const Texture& texture = textures_[id];
          if (texture.now.resource && texture.keep_top && texture.now.first < texture.minimum_first
              && (cut_id == HIT_TEXTURE_NONE || texture.now.bytes > textures_[cut_id].now.bytes)) {
            cut_id = id;
          }
        }
      }
      if (cut_id != HIT_TEXTURE_NONE) {
        const bool cut = Cut(cut_id, textures_[cut_id].now.first + 1);
        changes += (!waited && (cut || Waits(cut_id))) ? 1u : 0u;
      }
    }
    // An opacity source first [RX rtx_texture_streaming.h:61: always all mips, paid before the budget].
    std::ranges::stable_partition(raises_, [&](const auto& raise) { return textures_[raise.first].keep_top; });
    std::ranges::stable_partition(raises_, [&](const auto& raise) { return Waits(raise.first); });
    short_tops_ = 0;
    for (const auto& [id, first] : raises_) {
      Texture& texture = textures_[id];
      const bool waited = Waits(id);
      uint64_t begun = 0;  // the others that wait
      for (const Pool& pool : pools_) begun += (pool.waiting && pool.waiting->id != id) ? pool.waiting->bytes : 0;
      const auto fits = [&](uint32_t mip) { return Used() + begun + BytesFrom(texture, mip) + largest_cut_ <= budget_; };
      uint32_t reached = first;
      if (!fits(reached)) {
        if (!texture.keep_top) continue;
        ++short_tops_;
        // With nothing left to go, the finest that fits; one that waits for its heap goes on: the change on its way is its own.
        if (!waited && (changes != 0 || !retired_.empty())) continue;
        while (reached < texture.now.first && !fits(reached)) ++reached;
      }
      if (reached == texture.now.first || (!waited && changes >= MAX_LOADS)) continue;
      const bool made = Make(id, reached, &texture.load);
      changes += (!waited && (made || Waits(id))) ? 1u : 0u;
      if (!made) continue;
      StartLoad(&texture, texture.version);
      Ask(id, true);
#ifdef RENODX_TW_TEST_HIT_TEXTURES
      if (fault_ == HitTextureFault::INDEX_BEFORE_COPY) {
        rows_.insert_or_assign(id, HitTextureEntry{.descriptor = texture.load.descriptor, .first_mip = reached, .mips = texture.mips,
                                                   .size = texture.width | (texture.height << 16u)});
      }
#endif
    }
    // A heap that came and that its texture did not take now: it is not wanted any more, unless its bytes are still to come
    // (awaited) or this list wrote it over (touched_).
    for (Pool& pool : pools_) {
      if (!pool.waiting || pool.asked) continue;
      const Texture& texture = textures_[pool.waiting->id];
      if (texture.released || (!texture.awaited && !std::ranges::binary_search(touched_, pool.waiting->id))) {
        pool.waiting.reset();
      }
    }
  }

  // Fewer mips: a smaller texture filled from this one, in this list. Within the budget only if both fit; above it always
  // (check M2: nothing else brings the use down). False: not now.
  bool Cut(uint32_t id, uint32_t first) {
    Texture& texture = textures_[id];
    if (Used() <= budget_ && Used() + BytesFrom(texture, first) > budget_) return false;
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    if (fault_ == HitTextureFault::CUT_IN_RECORD_ONLY) {
      const uint64_t bytes = BytesFrom(texture, first);
      stored_bytes_ -= texture.now.bytes - bytes;
      texture.now.bytes = bytes;
      texture.now.first = first;
      return true;
    }
#endif
    Stored smaller;
    if (!Make(id, first, &smaller)) return false;
    moves_.push_back({texture.now.resource.Get(), first - texture.now.first, smaller.resource.Get(), 0, texture.mips - first});
    Transition(&texture.now, D3D12_RESOURCE_STATE_COPY_SOURCE);
    RetireStored(&texture.now);
    texture.now = std::move(smaller);
    texture.cut_value = value_;
    SetRow(id);
    Ask(id, true);
    return true;
  }

  static D3D12_RESOURCE_BARRIER Barrier(ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    return {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
            .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = before, .StateAfter = after}};
  }
  void Transition(Stored* stored, D3D12_RESOURCE_STATES after) {
    if (stored->state == after) return;
    barriers_.push_back(Barrier(stored->resource.Get(), stored->state, after));
    stored->state = after;
  }

  // The samples since the last list to the CPU, the counters to zero. Buffers begin a list in COMMON (they decay to it).
  void RecordFeedback(ID3D12GraphicsCommandList2* list) {
    if (textures_.empty()) return;
    auto readback = std::ranges::find(readbacks_, 0u, &Readback::value);
    if (readback == readbacks_.end()) {
      if (!AddReadback()) return;
      readback = std::prev(readbacks_.end());
    }
    readback->count = static_cast<uint32_t>(textures_.size());
    readback->value = value_;
    const uint64_t bytes = uint64_t{readback->count} * HIT_TEXTURE_FEEDBACK_LEVELS * sizeof(uint32_t);
    auto barrier = Barrier(feedback_.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->ResourceBarrier(1, &barrier);
    list->CopyBufferRegion(readback->buffer.Get(), 0, feedback_.Get(), 0, bytes);
    barrier = Barrier(feedback_.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    list->ResourceBarrier(1, &barrier);
    list->CopyBufferRegion(feedback_.Get(), 0, zeros_.Get(), 0, bytes);
    barrier = Barrier(feedback_.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    list->ResourceBarrier(1, &barrier);
  }

  // Pages -> buffer -> textures: a page's whole-number texel is a block, which only a buffer's bytes can become.
  void CopyPages(ID3D12GraphicsCommandList2* list) {
    struct Row {
      const Copy* copy;
      D3D12_PLACED_SUBRESOURCE_FOOTPRINT page;
      D3D12_PLACED_SUBRESOURCE_FOOTPRINT texture;
    };
    constexpr auto round_up = [](uint64_t value, uint64_t unit) { return (value + unit - 1) / unit * unit; };
    std::vector<D3D12_RESOURCE_BARRIER> page_barriers;
    for (const auto& page : pages_) {
      if (page) page_barriers.push_back(Barrier(page.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE));
    }
    list->ResourceBarrier(static_cast<UINT>(page_barriers.size()), page_barriers.data());
    std::vector<Row> rows;
    for (size_t next = 0; next < copies_.size();) {
      rows.clear();
      for (uint64_t used = 0; next < copies_.size(); ++next) {
        const Copy& copy = copies_[next];
        const auto& shape = hit_textures::PAGES[copy.kind];
        const auto pitch = static_cast<UINT>(round_up(uint64_t{copy.size.width} * shape.unit_bytes, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT));
        const uint64_t bytes = round_up(uint64_t{pitch} * copy.size.height, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
        if (used + bytes > TRANSIT_BYTES) break;
        rows.push_back({&copy, {used, {pages_[copy.kind]->GetDesc().Format, copy.size.width, copy.size.height, 1, pitch}},
                        {used, {copy.to->GetDesc().Format, copy.size.width * shape.unit_texels, copy.size.height * shape.unit_texels, 1, pitch}}});
        used += bytes;
      }
      auto barrier = Barrier(transit_.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
      list->ResourceBarrier(1, &barrier);
      for (const auto& [copy, page, texture] : rows) {
        const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = transit_.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = page};
        const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = pages_[copy->kind].Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
        const D3D12_BOX box = {copy->from[0], copy->from[1], 0, copy->from[0] + copy->size.width, copy->from[1] + copy->size.height, 1};
        list->CopyTextureRegion(&to, 0, 0, 0, &from, &box);
      }
      barrier = Barrier(transit_.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
      list->ResourceBarrier(1, &barrier);
      for (const auto& [copy, page, texture] : rows) {
        const uint32_t unit_texels = hit_textures::PAGES[copy->kind].unit_texels;
        const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = copy->to, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = copy->mip};
        const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = transit_.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = texture};
        list->CopyTextureRegion(&to, copy->place[0] * unit_texels, copy->place[1] * unit_texels, 0, &from, nullptr);
      }
      barrier = Barrier(transit_.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
      list->ResourceBarrier(1, &barrier);
    }
    for (auto& barrier : page_barriers) std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    list->ResourceBarrier(static_cast<UINT>(page_barriers.size()), page_barriers.data());
  }

  void RecordCopies(ID3D12GraphicsCommandList2* list) {
    const auto flush = [&](std::span<const D3D12_RESOURCE_BARRIER> barriers) {
      if (!barriers.empty()) {
        list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
      }
    };
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    if (fault_ == HitTextureFault::NO_ALIASING_BARRIER) {
      placed_ = false;
    }
#endif
    if (std::exchange(placed_, false)) {
      // Textures in places other ones had before [d3d12-resource-aliasing-barrier: null, null = any placed resource].
      const D3D12_RESOURCE_BARRIER aliasing = {.Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING};
      list->ResourceBarrier(1, &aliasing);
#ifdef RENODX_TW_TEST_HIT_TEXTURES
      test_unnamed_places_.clear();
#endif
    }
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    test_unaliased_ += static_cast<uint32_t>(std::exchange(test_unnamed_places_, {}).size());  // the copies into them come next
#endif
    // Whole updates go over textures read until now; everything else is new and in COPY_DEST. The kept mips are read after
    // every page's bytes are in: a texture written over may give its mips to a finer one in this same list.
    const auto sources = std::ranges::stable_partition(
        barriers_, [](const D3D12_RESOURCE_BARRIER& barrier) { return barrier.Transition.StateAfter == D3D12_RESOURCE_STATE_COPY_DEST; });
    flush({barriers_.begin(), sources.begin()});
    if (!copies_.empty()) {
      CopyPages(list);
    }
    flush(sources);
    for (const Move& move : moves_) {
      for (uint32_t mip = 0; mip < move.mips; ++mip) {
        const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = move.to, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = move.to_mip + mip};
        const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = move.from, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = move.from_mip + mip};
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
      }
    }

    // The rows after the bytes, before this list's traces.
    barriers_.clear();
    for (const uint32_t id : touched_) {
      if (textures_[id].now.resource) Transition(&textures_[id].now, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }
    for (const auto& [id, row] : rows_) {
      if (textures_[id].now.resource) Transition(&textures_[id].now, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }
    flush(barriers_);
    WriteRows(list);
  }

  // rows_ into the table, readable by the traces after them. Never without a turn behind a copy into the table (its clearing):
  // WriteBufferImmediate overtakes one in the same state, measured on an RTX 5090.
  void WriteRows(ID3D12GraphicsCommandList2* list) {
    if (rows_.empty()) return;
    auto barrier = Barrier(table_.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
    list->ResourceBarrier(1, &barrier);
    for (const auto& [id, row] : rows_) {
      const auto words = std::bit_cast<std::array<UINT, sizeof(HitTextureEntry) / sizeof(UINT)>>(row);
      std::array<D3D12_WRITEBUFFERIMMEDIATE_PARAMETER, words.size()> writes = {};
      for (size_t word = 0; word < words.size(); ++word) {
        writes[word] = {table_->GetGPUVirtualAddress() + (uint64_t{id} * sizeof(HitTextureEntry)) + (word * sizeof(UINT)), words[word]};
      }
      list->WriteBufferImmediate(static_cast<UINT>(writes.size()), writes.data(), nullptr);
#ifdef RENODX_TW_TEST_HIT_TEXTURES
      test_rows_.resize(std::max<size_t>(test_rows_.size(), size_t{id} + 1), UINT32_MAX);
      test_rows_[id] = (row.mips != 0 ? row.descriptor : UINT32_MAX);
#endif
    }
    barrier = Barrier(table_.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    list->ResourceBarrier(1, &barrier);
  }

  // The probes' textures to the CPU, as they arrived.
  void RecordProbes(ID3D12GraphicsCommandList2* list) {
    for (const uint32_t id : std::exchange(probes_wanted_, {})) {
      Texture& texture = textures_[id];
      Probe probe = {.kind = id - 1, .decoded = id - 1 >= hit_textures::PAGE_DECODED_RGBA8 && block_->to_helper.route == hit_textures::ROUTE_DECODED, .value = value_};
      const D3D12_RESOURCE_DESC desc = texture.now.resource->GetDesc();
      UINT64 bytes = 0;
      device_->GetCopyableFootprints(&desc, 0, desc.MipLevels, 0, probe.places.data(), nullptr, nullptr, &bytes);
      if (!MakeBuffer(bytes, D3D12_RESOURCE_FLAG_NONE, &probe.buffer, D3D12_HEAP_TYPE_READBACK)) continue;
      const auto barrier = Barrier(texture.now.resource.Get(), texture.now.state, D3D12_RESOURCE_STATE_COPY_SOURCE);
      list->ResourceBarrier(1, &barrier);
      for (uint32_t mip = 0; mip < desc.MipLevels; ++mip) {
        const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = probe.buffer.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = probe.places[mip]};
        const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = texture.now.resource.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = mip};
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
      }
      RetireStored(&texture.now);
      --resident_count_;
      texture = {};
      probes_.push_back(std::move(probe));
    }
  }

  void ReadProbes(uint64_t completed) {
    std::erase_if(probes_, [&](Probe& probe) {
      if (probe.value > completed) return false;
      const ComPtr<ID3D12Resource> buffer = probe.buffer;
      retired_.push_back({.resource = std::move(probe.buffer), .value = probe.value});  // to the worker with the next Retire
      void* mapped = nullptr;
      if (FAILED(buffer->Map(0, nullptr, &mapped))) return true;
      const auto* data = static_cast<const uint8_t*>(mapped);
      const auto& shape = hit_textures::PAGES[probe.kind];
      size_t wrong = 0;
      for (uint32_t mip = 0; mip < hit_textures::PROBE_MIPS; ++mip) {
        const uint32_t side = hit_textures::Units(hit_textures::Side(hit_textures::PROBE_SIZE, mip), shape.unit_texels);
        for (uint32_t y = 0; y < side; ++y) {
          const uint8_t* row = data + probe.places[mip].Offset + (size_t{y} * probe.places[mip].Footprint.RowPitch);
          for (uint32_t offset = 0; offset < side * shape.unit_bytes; ++offset) {
            if (probe.kind == hit_textures::PAGE_BGRX8 && offset % 4 == 3) continue;  // the X byte means nothing
            constexpr std::array<uint32_t, 4> RGBA_IN_BGRA = {2, 1, 0, 3};
            const uint32_t texel = (y * side) + (offset / shape.unit_bytes);
            // A decoded page is made from a BGRA8 texture of these bytes: its red is their third.
            const uint32_t source = (probe.decoded ? (texel * 4) + RGBA_IN_BGRA[offset % shape.unit_bytes] : (y * side * shape.unit_bytes) + offset);
            wrong += (row[offset] != hit_textures::ProbeByte(probe.kind, mip, source) ? 1 : 0);
          }
        }
      }
      buffer->Unmap(0, nullptr);
      probe_done_ |= 1u << probe.kind;
      // Sent once more meanwhile and without room: nobody sends it again now that it is answered, and it would wait for ever.
      textures_[probe.kind + 1].awaited = false;
      if (wrong == 0) {
        probe_passed_ |= 1u << probe.kind;
      }
      return true;
    });
  }

  HANDLE mapping_ = nullptr;
  hit_textures::Block* block_ = nullptr;
  ComPtr<ID3D12Device> device_;
  ComPtr<IDXGIAdapter3> adapter_;
  ComPtr<ID3D12DescriptorHeap> heap_;
  uint32_t first_descriptor_ = 0;
  uint32_t descriptor_size_ = 0;
  bool unaligned_blocks_ = false;
  LARGE_INTEGER frequency_ = {};
  LARGE_INTEGER started_ = {};
  uint32_t session_ = 0;
  uint32_t epoch_ = 0;
  uint32_t taken_ = 0;  // the last list's serial
  uint64_t request_ = 0;  // the last one that came with a list
  uint64_t value_ = 0;  // the fence value of the newest list that reads the rows
  uint64_t completed_ = 0;

  ComPtr<ID3D12Resource> table_;
  ComPtr<ID3D12Resource> feedback_;
  ComPtr<ID3D12Resource> zeros_;
  ComPtr<ID3D12Resource> transit_;
  uint32_t game_process_ = 0;
  uint32_t pages_serial_ = 0;
  uint32_t pages_asked_ = 0;
  uint32_t next_open_ = 0;
  std::array<ComPtr<ID3D12Resource>, hit_textures::PAGE_KINDS> pages_;
  std::array<uint64_t, hit_textures::PAGE_KINDS> page_bytes_ = {};
  std::vector<Readback> readbacks_;
  std::vector<uint32_t> level_sums_;
  uint64_t missing_samples_ = 0;

  std::vector<Texture> textures_;  // by id
#if __has_include("rt_recorder_build.h")  // as rt_d3d12.hpp's RENODX_RECORDER
  std::map<ID3D12Resource*, uint32_t> played_views_;  // Put's textures' descriptors
#endif
  dxvk::TextureStreaming policy_;  // its stamps are the ids
  std::vector<std::array<uint32_t, RELATED_PER_TEXTURE>> related_;
  std::map<std::tuple<DXGI_FORMAT, uint32_t, uint32_t, uint32_t>, uint64_t> sizes_;
  std::array<Pool, POOLS> pools_;
  std::vector<Stored> retired_;
  std::deque<uint32_t> free_descriptors_;
  uint32_t next_descriptor_ = 1;  // 0: the empty view (MakeViews)
  uint32_t resident_count_ = 0;
  uint32_t short_tops_ = 0;
  uint64_t largest_cut_ = 0;  // the reserve below the budget: the largest new texture a cut can make
  uint64_t budget_ = 0;
  uint64_t lasting_budget_ = 0;  // the same once `room_kept_` is taken: the ground's side is chosen by it, once a scene [OURS OP-458]
  uint64_t tops_room_ = 0;  // what the opacity sources need of it (Decide)
  uint64_t other_bytes_ = 0;
  uint64_t room_kept_ = 0;
  uint64_t beside_kept_ = 0;
  uint64_t fixed_bytes_ = 0;        // the buffers and the pages
  uint64_t stored_bytes_ = 0;       // the textures', the retired ones too
  uint64_t retired_bytes_ = 0;      // of those
  uint64_t heaps_bytes_ = 0;        // their heaps, whole
  std::function<std::optional<uint64_t>()> card_free_;
  uint32_t largest_side_ = 0;
  std::chrono::steady_clock::time_point card_next_;  // not asked before
  std::optional<int64_t> beside_both_;               // what its last answer had beside both processes' use; none: nobody says
  uint64_t shared_bytes_ = 0;
  uint64_t card_used_ = 0;          // by all programs; where nobody says, by this process and the game
  uint64_t card_limit_ = UINT64_MAX;  // memory is short above it
  bool materials_ = false;            // a texture that is no cut-out's mask is there (Change)

  // One list's.
  std::vector<hit_textures::Want> wants_;  // those a block had no room for go with the next one
  std::vector<std::pair<uint32_t, uint32_t>> raises_;  // id, first mip
  std::vector<Copy> copies_;
  std::vector<Move> moves_;
  std::map<uint32_t, HitTextureEntry> rows_;  // one a texture, its last: no place of the table is written twice in one state
  std::vector<D3D12_RESOURCE_BARRIER> barriers_;
  std::vector<uint32_t> touched_;
  bool placed_ = false;

  bool rows_reset_ = false;
  std::deque<uint32_t> forgotten_;
  std::vector<uint32_t> probes_wanted_;
  std::vector<Probe> probes_;
  uint32_t probe_done_ = 0;
  uint32_t probe_passed_ = 0;

  std::mutex worker_mutex_;  // of what follows (std::mutex: the condition variable's)
  std::condition_variable_any worker_wakes_;
  bool buffers_there_ = false;
  std::optional<PageSet> page_order_;
  std::optional<PageSet> opened_pages_;
  std::vector<HeapOrder> orders_;
  std::vector<std::pair<HeapOrder, ComPtr<ID3D12Heap>>> made_;
  std::vector<ComPtr<ID3D12Pageable>> let_go_;
  std::jthread worker_;  // last: it ends before anything it uses goes
};

}  // namespace twattila::dlaa_helper
