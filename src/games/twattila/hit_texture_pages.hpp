/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The hit materials' page writer (R-2386, d_hit_materials_1220.md W2): the game's material textures, read on the GPU and
// never changed, cloned or given a new view, into transfer pages the helper opens. The helper decides which mips it holds
// (dlaa_helper/rt_hit_textures.hpp); this sends a texture's smallest mips with its first draw, the mips the helper asks for,
// and all of what it holds again when the game writes the texture.
#pragma once

#include <windows.h>

#include <d3d11_4.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <format>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <embed/shaders.h>

#include "../../utils/log.hpp"
#include "./compute_bindings.hpp"
#include "./dlaa_bridge.hpp"
#include "./hit_textures.h"

namespace twattila::hit_textures {

// A texture no draw used for so long is let go of [OURS: Remix retains the textures of every live instance's material and
// releases them with it (rtx_scene_manager.cpp:1826-1886); the add-on sees draws, not instances, and keeps a caster that is
// not drawn any more for as many frames]; an id is used again only as long after its texture went, so that no surface still
// names it.
constexpr uint32_t RECENT_FRAMES = 300;

class PageWriter {
 public:
  // The content key: the hash of mip 0's bytes with the way it is read [RX rtx_texture.h:133-150]: hash, view format, size, mips.
  using Content = std::tuple<uint64_t, uint32_t, uint32_t, uint32_t>;

  PageWriter() = default;
  PageWriter(const PageWriter&) = delete;
  PageWriter& operator=(const PageWriter&) = delete;
  ~PageWriter() { Reset(); }

  // A draw that is captured binds `view` in a material's role: its id for the material, HIT_TEXTURE_NONE where it can not
  // cross (a format without a page, no route on this PC). `flags`: DEFINE_*, this role's; the texture gets what all of its
  // roles need. An array's layers have ids of their own that follow each other, the first one's returned.
  uint32_t Use(ID3D11ShaderResourceView* view, uint32_t flags = 0) {
    if (view == nullptr) return HIT_TEXTURE_NONE;
    {
      const std::shared_lock lock(mutex_);  // almost every call: nothing new
      if (const auto found = views_.find(view); found != views_.end() && WithRole(textures_[found->second].define.flags, flags) == textures_[found->second].define.flags) {
        MarkUsed(found->second);
        return found->second;
      }
    }
    const std::unique_lock lock(mutex_);
    if (const auto found = views_.find(view); found != views_.end()) {
      AddRole(found->second, flags);
      MarkUsed(found->second);
      return found->second;
    }
    if (route_ == ROUTE_NONE && route_known_) return HIT_TEXTURE_NONE;
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
    view->GetDesc(&view_desc);
    Microsoft::WRL::ComPtr<ID3D11Resource> resource;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    view->GetResource(resource.GetAddressOf());
    const bool array = view_desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    if ((!array && view_desc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D) || FAILED(resource.As(&texture))) return HIT_TEXTURE_NONE;
    if (FamilyOf(view_desc.Format).kind == PAGE_KINDS) {
      if (refused_formats_.insert(view_desc.Format).second) {
        renodx::utils::log::i(std::format("[Total War] Hit materials: no page for a texture of DXGI format {} (its role's fallback).", static_cast<uint32_t>(view_desc.Format)));
      }
      return HIT_TEXTURE_NONE;
    }
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    const uint32_t base_mip = (array ? view_desc.Texture2DArray.MostDetailedMip : view_desc.Texture2D.MostDetailedMip);
    const uint32_t mips = std::min(array ? view_desc.Texture2DArray.MipLevels : view_desc.Texture2D.MipLevels, desc.MipLevels - base_mip);
    const uint32_t first_layer = (array ? view_desc.Texture2DArray.FirstArraySlice : 0);
    const uint32_t layers = (array ? std::min(view_desc.Texture2DArray.ArraySize, desc.ArraySize - first_layer) : 1);
    // Another view of a texture that is known, read the same way.
    const Source source = {.texture = texture.Get(), .format = view_desc.Format, .first_layer = first_layer, .layers = layers, .base_mip = base_mip};
    if (const auto known = sources_.find(source); known != sources_.end()) {
      textures_[known->second].views.emplace_back(view);
      views_.emplace(view, known->second);
      AddRole(known->second, flags);
      MarkUsed(known->second);
      return known->second;
    }
    const uint32_t id = TakeIds(layers);
    if (id == HIT_TEXTURE_NONE) return HIT_TEXTURE_NONE;
    for (uint32_t layer = 0; layer < layers; ++layer) {
      textures_[id + layer] = {
          .views = {view},
          .sources = {source},
          .layers = layers,
          .layer = layer,
          .array_view = array,
          .define = {.id = id + layer, .size = Side(desc.Width, base_mip) | (Side(desc.Height, base_mip) << 16u), .mips = mips,
                     .view_format = static_cast<uint32_t>(view_desc.Format), .flags = flags},
          .state = State::NEW,
          .last_used = frame_,
          .version = textures_[id + layer].version,
      };
      changed_.push_back(id + layer);
    }
    sources_.emplace(source, id);
    by_resource_.emplace(texture.Get(), id);
    holds_any_.store(true, std::memory_order_relaxed);
    if ((desc.BindFlags & (D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS)) != 0) {
      holds_targets_.store(true, std::memory_order_relaxed);
    }
    views_.emplace(view, id);
    return id;
  }

  // `id` stays although no draw uses it: a mesh in the rays that the game does not draw now has it. Asked with the mesh's capture (a
  // texture the game lets go of before the first walk would go at once, LetGo) and again within KEPT_FRAMES. A texture the game
  // itself let go of stays too: its last views are this class's. False: `id` is nobody's texture any more, or on its way to
  // another's; the mesh is to be captured again. [RX rtx_texture_manager.cpp:1130 retainTexture: each live instance holds its own.]
  [[nodiscard]] bool Keep(uint32_t id) {
    const std::shared_lock lock(mutex_);
    if (id < FIRST_ID || id >= textures_.size() || (textures_[id].state != State::NEW && textures_[id].state != State::LIVE)) return false;
    std::atomic_ref(textures_[id - textures_[id].layer].kept).store(frame_, std::memory_order_relaxed);
    return true;
  }

  // What `id` shows: empty until its hash is back, a few frames after its first pages went.
  [[nodiscard]] std::optional<Content> ContentOf(uint32_t id) const {
    const std::shared_lock lock(mutex_);
    return (id >= FIRST_ID && id < textures_.size() && textures_[id].state == State::LIVE) ? textures_[id].content : std::nullopt;
  }

  // The texture with this content (HIT_TEXTURE_NONE: none the game has bound and still holds).
  [[nodiscard]] uint32_t Find(const Content& content) const {
    const std::shared_lock lock(mutex_);
    const auto known = contents_.find(content);
    return (known != contents_.end() && textures_[known->second].state == State::LIVE && textures_[known->second].content == content) ? known->second : HIT_TEXTURE_NONE;
  }

  // The game's writes into a texture this class held at the time (its address: ids come and go with Merge and Written): one more means that
  // what was captured or baked from it is out of date.
  [[nodiscard]] uint32_t Version(ID3D11Resource* resource) const {
    const std::shared_lock lock(mutex_);
    const auto found = writes_.find(resource);
    return found != writes_.end() ? found->second : 0;
  }

  // The hash of the bytes of `id`'s first mip (Content), the same for the same picture in every start of the game. None: not worked out yet; it
  // is a few frames after the texture's mips went to the helper.
  [[nodiscard]] std::optional<uint64_t> KeyOf(uint32_t id) const {
    const std::shared_lock lock(mutex_);
    if (id >= textures_.size() || !textures_[id].content) return std::nullopt;
    return std::get<0>(*textures_[id].content);
  }

  // A material reads `related` where it reads `sampled`: a sample of the one asks for the other's mips too. Remix says it with
  // every texture it tracks and after every clear [RX rtx_texture_manager.cpp:1103-1108, :1182-1188], RTXTS with every update
  // [FeedbackManager.cpp:139-143 MatchPrimaryTexture]; here it goes whenever the helper hears of the second of the two.
  void Relate(uint32_t sampled, uint32_t related) {
    if (sampled == HIT_TEXTURE_NONE || related == HIT_TEXTURE_NONE || sampled == related) return;
    const uint64_t relation = (uint64_t{sampled} << 32u) | related;
    {
      const std::shared_lock lock(mutex_);
      if (relations_.contains(relation)) return;
    }
    const std::unique_lock lock(mutex_);
    if (std::max(sampled, related) >= textures_.size() || !relations_.insert(relation).second) return;
    Texture& first = textures_[sampled];
    Texture& second = textures_[related];
    if (std::ranges::find(first.partners, related) == first.partners.end()) {
      first.partners.push_back(related);
      second.partners.push_back(sampled);
    }
    if (first.held && second.held) {
      new_relations_.push_back({sampled, related});
    }
  }

  // Whether the game's writes concern this class at all: of any texture, of one it can draw or compute into.
  [[nodiscard]] bool HoldsAny() const { return holds_any_.load(std::memory_order_relaxed); }
  [[nodiscard]] bool HoldsTargets() const { return holds_targets_.load(std::memory_order_relaxed); }
  [[nodiscard]] bool Holds(ID3D11Resource* resource) const {
    const std::shared_lock lock(mutex_);
    return by_resource_.contains(resource);
  }

  // The game wrote `resource` (a copy or an update into it, a map of a dynamic one, a render target or UAV binding): what the
  // helper holds of it goes again with the next pages. Called once the write is in the immediate context: a deferred one's
  // writes at its ExecuteCommandList, else the old bytes go as the new ones.
  void Written(ID3D11Resource* resource) {
    if (!Holds(resource)) return;
    const std::unique_lock lock(mutex_);
    ++writes_[resource];
    const auto [begin, end] = by_resource_.equal_range(resource);
    std::vector<uint32_t> ids;
    std::transform(begin, end, std::back_inserter(ids), [](const auto& entry) { return entry.second; });
    for (const uint32_t first_id : ids) {
      Texture& first = textures_[first_id];
      if (first.sources.size() > 1) {
        // Two textures had the same bytes and one id (Merge): this one's draws take an id of its own again.
        for (const Source& source : first.sources) {
          if (static_cast<ID3D11Resource*>(source.texture) == resource) sources_.erase(source);
        }
        std::erase_if(first.sources, [&](const Source& source) { return static_cast<ID3D11Resource*>(source.texture) == resource; });
        std::erase_if(first.views, [&](const auto& view) {
          Microsoft::WRL::ComPtr<ID3D11Resource> viewed;
          view->GetResource(viewed.GetAddressOf());
          return viewed.Get() == resource && views_.erase(view.Get()) != 0;
        });
        by_resource_.erase(std::ranges::find(by_resource_, std::pair<ID3D11Resource* const, uint32_t>(resource, first_id)));
        if (first.sending) {
          Send(&first, first.first, first.first, first.define.mips);  // what went may have been this one's new bytes
        }
        continue;
      }
      for (uint32_t layer = 0; layer < first.layers; ++layer) {
        Texture& texture = textures_[first_id + layer];
        ++texture.version;
        ForgetContent(&texture);
        if (!texture.hashing) {
          texture.hashing = true;
          hash_queue_.push_back(texture.define.id);
        }
        if (texture.held) {
          Send(&texture, texture.first, texture.first, texture.define.mips);
        }
      }
    }
  }

  // This frame's bytes into the pages, before the frame's first request that traces. Nothing while the helper may still read
  // them unwaited for: BeforeSharedWrites is the wait, and an opening request (seconds) has none yet.
  void Write(ID3D11DeviceContext* context) {
    const std::unique_lock lock(mutex_);
    ++frame_;
    written_ = true;
    list_ready_ = false;
    LetGo();  // also while nothing can be sent: the game's textures are not held for nobody
    auto& bridge = dlaa_bridge::bridge;
    if (bridge.process == nullptr || bridge.failed || bridge.watchdog.failed.load() || bridge.opening.active) return;
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    context->GetDevice(device.GetAddressOf());
    if (device != device_) {
      // Not for the first one: this frame's draws came before this call, and their meshes have the ids they were given.
      if (device_) ResetUnlocked();
      device_ = device;
    }
    if (block_ == nullptr && !OpenBlock()) {
      ++lists_without_masks_;  // with a block ReadAnswer counts
      return;
    }
    if (session_ == 0) {
      // The helper opens the block within a request; this empty list is what it finds there.
      list_ready_ = true;
      return;
    }
    if (route_known_ && route_ == ROUTE_NONE) return;
    if (!pages_made_ && !MakePages()) return;
    if (std::exchange(held_back_, false)) {
      list_ready_ = true;  // Fill had to wait: the pages still have this list's bytes, and nothing new goes over them before it went
      return;
    }
    if (next_pages_ && next_pages_->serial == next_open_) {
      pages_ = std::move(*next_pages_);  // the helper has its own hold on those before, for the lists that are out
      next_pages_.reset();
      next_asked_ = 0;
      renodx::utils::log::i(std::format("[Total War] Hit materials: from now on pages of kinds {:#x}.", pages_.kinds));
    }
    Again(std::exchange(list_, {}));  // of a frame whose request never went out
    shelves_ = {};
    waited_ = false;
    context_ = context;
    if (probing_) {
      WriteProbes();
    } else {
      std::erase_if(releases_, [&](uint32_t id) { return textures_[id].state != State::RELEASED; });  // brought back since (Merge)
      const auto released = releases_.begin() + std::min<size_t>(releases_.size(), MAX_RELEASES);
      list_.releases.assign(releases_.begin(), released);
      releases_.erase(releases_.begin(), released);
      WriteTextures();
      ReadHashes();
      NextPages();
    }
    context_ = nullptr;
    list_ready_ = true;
  }

  // Every present, traced or not: where Write did not run since the last one (the rays off, no camera, no helper), the frame is
  // counted and what nobody needs is let go of here.
  void Present() {
    const std::unique_lock lock(mutex_);
    if (std::exchange(written_, false)) return;
    ++frame_;
    LetGo();
  }

  // Inside the fill of the first request after Write: the last answer's part of the block is read, this list written. The helper's reads
  // of the pages for the last list are before Write's copies on the GPU either way (BeforeSharedWrites).
  void Fill() {
    const std::unique_lock lock(mutex_);
    if (!list_ready_ || block_ == nullptr) return;
    list_ready_ = false;
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    if (!test_any_order_)
#endif
    {
      // The helper's worker may still come to the last list: this one waits for the next frame's request. The last one's request done on
      // the GPU without a look at it: it had no trace.
      const bool looked_at = std::atomic_ref(block_->to_addon.looked).load(std::memory_order_acquire) == serial_;
      bool new_set = !looked_at && out_fence_ && out_fence_ != dlaa_bridge::bridge.fence;
#ifdef RENODX_TW_TEST_HIT_TEXTURES
      new_set = new_set && !test_unwaited_set_;
#endif
      if (new_set) {
        // The helper's worker is done with the last set's requests before it answers the first of this one: this one's answer is the one
        // to wait for. A set's values start again: none of this one's names the list that is still there, whose pages were written over.
        out_fence_ = dlaa_bridge::bridge.fence;
        out_value_ = dlaa_bridge::bridge.value;
        std::atomic_ref(block_->to_helper.value).store(0, std::memory_order_release);
      }
      if (!looked_at && out_fence_ && out_fence_ == dlaa_bridge::bridge.fence) {
        if (out_fence_->GetCompletedValue() <= out_value_) {
          held_back_ = true;
          return;
        }
      }
    }
    ReadAnswer();
    auto& input = block_->to_helper;
    if (session_ == 0) return;
    input.session = session_;
    input.serial = ++serial_;
    input.epoch = epoch_;
    input.route = route_;
    input.pages_serial = pages_.serial;
    input.next_serial = (next_pages_ ? next_pages_->serial : 0);
    input.next_kinds = (next_pages_ ? next_pages_->kinds : 0);
    input.game_bytes = GameBytes();
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    if (test_game_bytes_ != 0) {
      input.game_bytes = test_game_bytes_;
    }
#endif
    input.define_count = static_cast<uint32_t>(list_.defines.size());
    std::ranges::copy(list_.defines, input.defines.begin());
    input.run_count = static_cast<uint32_t>(list_.runs.size());
    std::ranges::copy(list_.runs, input.runs.begin());
    input.release_count = static_cast<uint32_t>(list_.releases.size());
    std::ranges::copy(list_.releases, input.releases.begin());
    input.relation_count = static_cast<uint32_t>(std::min<size_t>(new_relations_.size(), MAX_RELATIONS));
    std::copy_n(new_relations_.begin(), input.relation_count, input.relations.begin());
    sent_ = std::move(list_);
    sent_.pages_serial = pages_.serial;
    sent_.relations.assign(new_relations_.begin(), new_relations_.begin() + input.relation_count);
    new_relations_.erase(new_relations_.begin(), new_relations_.begin() + input.relation_count);
    list_ = {};
    out_value_ = dlaa_bridge::bridge.value;
    out_fence_ = dlaa_bridge::bridge.fence;
    std::atomic_ref(input.value).store(out_value_, std::memory_order_release);
  }

  // A new scene (a battle's or map's end): the game's textures are let go of at once, so that the next map loads into free
  // memory. What the helper has of them stays while its budget pays for it, and is found again by its content.
  void ReleaseAll() {
    const std::unique_lock lock(mutex_);
    ReleaseAllUnlocked();
    ForgetBudget();
  }

  // The device or the helper is gone.
  void Reset() {
    const std::unique_lock lock(mutex_);
    ResetUnlocked();
  }

  // The helper's scene went and its textures with it, or is still being made: the masks are on their way again (MasksOnTheirWay),
  // also before its next answer says so (ReadAnswer).
  void NewScene() {
    const std::unique_lock lock(mutex_);
    MasksWanted();
  }

  // Whether the rays may still meet a cut-out without its mask: the helper's textures are new and it has not taken a list yet that
  // left no mask behind. The pages are opened and probed over requests that trace, so the caller shows none of their pictures
  // [NV: donut ApplicationBase.cpp:54-68 has no RenderScene before every texture is finalized; RTXPT MaterialsBaker.cpp:1079
  // finishes the open loads before each trace]. A load that failed is not waited for [NV: RTXPT MaterialsBaker.cpp:1012-1013:
  // without its texture a surface is solid]: no route (no mask has an id then), or no block or memory for them in PROBE_LISTS lists
  // [OURS OP-345: the probes' count; NVIDIA's loads are on the CPU and say when they fail].
  [[nodiscard]] bool MasksOnTheirWay() const {
    const std::shared_lock lock(mutex_);
    return !masks_there_ && !by_resource_.empty() && lists_without_masks_ < PROBE_LISTS;
  }

  [[nodiscard]] uint32_t Route() const {
    const std::shared_lock lock(mutex_);
    return route_known_ ? route_ : ROUTE_NONE;
  }
  // The budget (0: the helper has not told this scene's yet) and what is used of it.
  [[nodiscard]] std::pair<uint64_t, uint64_t> Memory() const {
    const std::shared_lock lock(mutex_);
    return {budget_bytes_, used_bytes_};
  }

#ifdef RENODX_TW_TEST_HIT_TEXTURES
  bool test_no_wait_ = false;  // the pages written without BeforeSharedWrites
  bool test_any_order_ = false;  // a list written while the last one may not be read yet
  bool test_unwaited_set_ = false;  // the same, only with a new set's first request
  bool test_budget_kept_ = false;   // the last scene's budget stays
  bool test_old_answer_ = false;    // it comes back with the answer to that scene's last list
  uint32_t test_refused_route_ = ROUTE_NONE;
  uint32_t test_wrong_probe_ = PAGE_KINDS;  // route (b)'s probe of this kind goes with one wrong byte
  std::function<bool()> test_late_;  // whether a hash is not there yet: the test's word in place of the card's
  uint64_t test_game_bytes_ = 0;  // 0: this process's
  uint32_t test_untaken_ = 0;     // lists the helper did not take
  [[nodiscard]] uint64_t TestMerged() const { return merged_; }
  [[nodiscard]] bool TestOff() const { return route_known_ && route_ == ROUTE_NONE; }
#endif

 private:
  enum class State : uint32_t { FREE, NEW, LIVE, RELEASED };
  struct Source {
    ID3D11Texture2D* texture = nullptr;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    uint32_t first_layer = 0;
    uint32_t layers = 0;
    uint32_t base_mip = 0;
    bool operator==(const Source&) const = default;
  };  // a texture lives as long as an entry's views, which hold it
  struct SourceHash {
    size_t operator()(const Source& source) const {
      return std::hash<const void*>{}(source.texture) ^ (static_cast<size_t>(source.format) << 1u) ^ (size_t{source.first_layer} << 9u) ^ (size_t{source.base_mip} << 20u);
    }
  };
  struct ContentHash {
    size_t operator()(const Content& content) const { return static_cast<size_t>(std::get<0>(content)); }
  };
  struct Texture {
    // The game's, held while the helper may ask for its mips. The bytes are read through the first one's texture.
    std::vector<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> views;
    std::vector<Source> sources;
    uint32_t layers = 1;
    uint32_t layer = 0;
    bool array_view = false;
    Define define;
    State state = State::FREE;
    uint32_t last_used = 0;
    uint32_t kept = 0;     // the frame Keep was last asked for it (the first layer's); 0: never
    uint32_t version = 1;  // of its bytes
    bool held = false;     // the helper knows it and has its mips from `first` on (or was promised them)
    uint32_t first = 0;
    // What is on its way: mips `next` .. `end` - 1 (`part`: of `next`), for the helper's texture from `target` on.
    bool sending = false;
    bool sent_before = false;  // a part of it went with an earlier list
    uint32_t target = 0;
    uint32_t next = 0;
    uint32_t end = 0;
    uint32_t part = 0;
    std::optional<Content> content;
    bool hashing = false;
    std::vector<uint32_t> partners;  // the ids it has a relation with, either way round
  };
  struct Closes {
    using pointer = HANDLE;
    void operator()(HANDLE handle) const { CloseHandle(handle); }
  };
  struct Page {
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> uav;
    std::unique_ptr<HANDLE, Closes> handle;  // held as long as the page: an object's name ends with its last handle
  };
  struct PageSet {
    std::array<Page, PAGE_KINDS> pages;
    uint32_t serial = 0;
    uint32_t kinds = 0;  // bits 1 << PageKind: there is one
  };
  struct List {
    std::vector<Define> defines;
    std::vector<Run> runs;
    std::vector<uint32_t> releases;
    std::vector<Relation> relations;
    bool probes = false;
    bool every_mask = false;    // none it could have brought waits for a later one
    uint32_t pages_serial = 0;  // of the pages there when it went out
  };
  struct Shelf {
    uint32_t x = 0;
    uint32_t y = 0;
    uint32_t height = 0;
  };
  struct HashJob {
    uint32_t id = HIT_TEXTURE_NONE;
    uint32_t version = 0;
    uint32_t next_part = 0;
    bool done = false;     // every part dispatched
    bool reading = false;  // in a readback
  };

  static constexpr uint32_t HASH_SLOTS = 64;
  static constexpr uint32_t KEPT_FRAMES = 128;  // twice the 64 frames between two walks of Keep's caller

  // Atomic: Use's callers share the lock (every other reader has it alone).
  void MarkUsed(uint32_t id) {
    for (uint32_t layer = 0; layer < textures_[id].layers; ++layer) std::atomic_ref(textures_[id + layer].last_used).store(frame_, std::memory_order_relaxed);
  }

  static constexpr uint32_t WithRole(uint32_t known, uint32_t flags) { return ((known | flags) & (DEFINE_KEEP_TOP | DEFINE_EVERY_MIP)) | (known & flags & DEFINE_ONE_CHANNEL); }

  // A texture opaque at first and a cut-out later keeps its mip 0 from then on, as Remix's "can be made non-demotable after it
  // was first seen" [RX rtx_texture_manager.cpp:932-934]; one channel is enough only while every role reads one.
  void AddRole(uint32_t id, uint32_t flags) {
    for (uint32_t layer = 0; layer < textures_[id].layers; ++layer) {
      Texture& texture = textures_[id + layer];
      const uint32_t before = std::exchange(texture.define.flags, WithRole(texture.define.flags, flags));
      if (texture.define.flags == before) continue;
      if (texture.held && route_ == ROUTE_DECODED && ((before & ~texture.define.flags) & DEFINE_ONE_CHANNEL) != 0) {
        SendSmallest(&texture);  // the helper makes it anew, in another format
      }
      if (texture.state == State::LIVE) {
        texture.state = State::NEW;
        changed_.push_back(id + layer);
      }
    }
  }

  void ForgetContent(Texture* texture) {
    if (!texture->content) return;
    if (const auto known = contents_.find(*texture->content); known != contents_.end() && known->second == texture->define.id) {
      contents_.erase(known);
    }
    texture->content.reset();
  }

  // `count` ids in a row.
  uint32_t TakeIds(uint32_t count) {
    if (textures_.empty()) {
      textures_.resize(FIRST_ID);
    }
    if (count == 1 && !free_ids_.empty() && frame_ - free_ids_.front().second > RECENT_FRAMES) {
      const uint32_t id = free_ids_.front().first;
      free_ids_.pop_front();
      return id;
    }
    if (textures_.size() + count > HIT_TEXTURE_COUNT) return HIT_TEXTURE_NONE;
    const auto id = static_cast<uint32_t>(textures_.size());
    textures_.resize(id + count);
    return id;
  }

  bool OpenBlock() {
    const auto name = BlockName(GetCurrentProcessId());
    mapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Block), name.c_str());
    if (mapping_ == nullptr) return false;
    // It may exist: this process's of before a Reset, still open in the helper.
    block_ = static_cast<Block*>(MapViewOfFile(mapping_, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Block)));
    if (block_ == nullptr) {
      CloseHandle(std::exchange(mapping_, nullptr));
      return false;
    }
    // New memory is zeroed; `bytes` last, which the helper checks.
    serial_ = block_->to_helper.serial;
    last_serial_ = std::max({last_serial_, block_->to_helper.pages_serial, block_->to_helper.next_serial});
    epoch_ = block_->to_helper.epoch + 1;  // told with the first list: one of before a Reset may still be read
    block_->version = BLOCK_VERSION;
    block_->bytes = sizeof(Block);
    return true;
  }

  // Pages of `kinds` (bits 1 << PageKind), shared with the helper by name; one that can not be made is not among the set's.
  PageSet SharePages(uint32_t kinds) {
    PageSet set = {.serial = ++last_serial_};
    for (uint32_t kind = 0; kind < PAGE_KINDS; ++kind) {
      if ((kinds & (1u << kind)) == 0) continue;
      // By the decode pass: all pages of route (b), on route (a) an A8 texture's (CopyMip).
      const bool written = route_ == ROUTE_DECODED || kind == PAGE_DECODED_R8;
      const D3D11_TEXTURE2D_DESC desc = {.Width = PAGES[kind].width, .Height = PAGES[kind].height, .MipLevels = 1, .ArraySize = 1, .Format = PAGES[kind].format,
                                         .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                         .BindFlags = D3D11_BIND_SHADER_RESOURCE | (written ? static_cast<UINT>(D3D11_BIND_UNORDERED_ACCESS) : 0u),
                                         .MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED};
      // The two typeless pages by their own format on either route: a view of a typeless one can't be made.
      const DXGI_FORMAT read_format = (kind == PAGE_DECODED_R8 ? DXGI_FORMAT_R8_UINT : (kind == PAGE_DECODED_RGBA8 ? DXGI_FORMAT_R8G8B8A8_UINT : desc.Format));
      const CD3D11_SHADER_RESOURCE_VIEW_DESC srv(D3D11_SRV_DIMENSION_TEXTURE2D, read_format, 0, 1);
      const CD3D11_UNORDERED_ACCESS_VIEW_DESC uav(D3D11_UAV_DIMENSION_TEXTURE2D, read_format);
      Page page;
      HANDLE handle = nullptr;
      Microsoft::WRL::ComPtr<IDXGIResource1> resource;
      if (FAILED(device_->CreateTexture2D(&desc, nullptr, page.texture.GetAddressOf()))
          || FAILED(device_->CreateShaderResourceView(page.texture.Get(), &srv, page.srv.GetAddressOf()))
          || (written && FAILED(device_->CreateUnorderedAccessView(page.texture.Get(), &uav, page.uav.GetAddressOf())))
          || FAILED(page.texture.As(&resource))
          || FAILED(resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, PageName(GetCurrentProcessId(), set.serial, kind).c_str(),
                                                 &handle))) {
        continue;
      }
      page.handle.reset(handle);
      set.pages[kind] = std::move(page);
      set.kinds |= 1u << kind;
    }
    return set;
  }

  // The probes went over a page of every kind; from then on there is one where a texture needs it [NV: NVRHI d3d12-upload.cpp:137-163: a chunk
  // is made when none that is there takes the bytes], and the block kinds, which nearly all of a game's textures are. The helper opens the
  // next set beside the lists that still use this one, so that no list waits.
  void NextPages() {
    if (pages_.kinds == kinds_wanted_) {
      next_pages_.reset();
      return;
    }
    if (next_asked_ == kinds_wanted_) {
      if (++next_lists_ < PROBE_LISTS) return;  // on its way, or it could not be made a moment ago
      if (!std::exchange(next_late_logged_, true)) {
        renodx::utils::log::w(std::format("[Total War] Hit materials: pages of kinds {:#x} did not come in {} lists, kinds {:#x} are there; asked for again (said once).",
                                          kinds_wanted_, PROBE_LISTS, pages_.kinds));
      }
    }
    next_asked_ = kinds_wanted_;
    next_lists_ = 0;
    next_pages_.reset();
    if (PageSet next = SharePages(kinds_wanted_); next.kinds == kinds_wanted_) {
      next_pages_ = std::move(next);
    }
  }

  // The route's pages, one of every kind for the probes. Route (a) first, (b) where (a)'s pages or their probe fail, else none.
  bool MakePages() {
    D3D11_FEATURE_DATA_D3D11_OPTIONS options = {};
    D3D11_FEATURE_DATA_D3D11_OPTIONS5 options5 = {};
    const bool shares = SUCCEEDED(device_->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof(options))) && options.ExtendedResourceSharing
                        && SUCCEEDED(device_->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS5, &options5, sizeof(options5)))
                        && options5.SharedResourceTier >= D3D11_SHARED_RESOURCE_TIER_2;
    if (!shares) {
      EndRoute("this GPU's D3D11 does not share the pages' formats");
      return false;
    }
    if (route_ == ROUTE_NONE) {
      route_ = ROUTE_BYTES;
    }
    uint32_t kinds = 0;
    for (uint32_t kind = 0; kind < PAGE_KINDS; ++kind) kinds |= (OnRoute(kind, route_) ? 1u << kind : 0u);
    ClosePages();
    pages_ = SharePages(kinds);
    if (pages_.kinds != kinds) {
      NextRoute(std::format("pages of kinds {:#x} could not be shared", kinds & ~pages_.kinds));
      return false;
    }
    pages_made_ = true;
    probing_ = true;
    probes_sent_ = false;
    probe_waits_ = 0;
    return true;
  }

  void ClosePages() {
    pages_ = {};
    next_pages_.reset();
    next_asked_ = 0;
  }

  void EndRoute(const std::string& reason) {
    route_ = ROUTE_NONE;
    route_known_ = true;
    probing_ = false;
    ClosePages();
    ReleaseAllUnlocked();
    renodx::utils::log::w(std::format("[Total War] Hit materials: off on this PC, {}: leaves and grass cards cast no traced shadow, fences and other cut-outs a solid one.", reason));
  }
  void NextRoute(const std::string& reason) {
    pages_made_ = false;
    probing_ = false;
    if (route_ == ROUTE_BYTES) {
      renodx::utils::log::w(std::format("[Total War] Hit materials: {}: the textures go decoded.", reason));
      route_ = ROUTE_DECODED;
      return;
    }
    EndRoute(reason);
  }

  // A texture of known bytes for each page kind of the route, sent as any other.
  void WriteProbes() {
    if (std::exchange(probes_sent_, true)) return;
    list_.probes = true;
    probe_lists_ = 0;
    for (uint32_t kind = 0; kind < PAGE_KINDS; ++kind) {
      if (!OnRoute(kind, route_)) continue;
      const bool decoded = route_ == ROUTE_DECODED;
      constexpr std::array<DXGI_FORMAT, PAGE_KINDS> FORMATS = {DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM,
                                                               DXGI_FORMAT_B8G8R8X8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8_UNORM};
      const DXGI_FORMAT format = (decoded ? DXGI_FORMAT_B8G8R8A8_UNORM : FORMATS[kind]);
      const uint32_t unit_texels = (decoded ? 1 : PAGES[kind].unit_texels);
      const uint32_t unit_bytes = (decoded ? 4 : PAGES[kind].unit_bytes);
      std::array<std::vector<uint8_t>, PROBE_MIPS> bytes;
      std::array<D3D11_SUBRESOURCE_DATA, PROBE_MIPS> data = {};
      for (uint32_t mip = 0; mip < PROBE_MIPS; ++mip) {
        const uint32_t side = Units(Side(PROBE_SIZE, mip), unit_texels);
        bytes[mip].resize(size_t{side} * side * unit_bytes);
        for (uint32_t offset = 0; offset < bytes[mip].size(); ++offset) bytes[mip][offset] = ProbeByte(kind, mip, offset);
#ifdef RENODX_TW_TEST_HIT_TEXTURES
        if (decoded && kind == test_wrong_probe_ && mip == 0) bytes[mip][1] ^= 0x80;
#endif
        data[mip] = {.pSysMem = bytes[mip].data(), .SysMemPitch = side * unit_bytes};
      }
      const D3D11_TEXTURE2D_DESC desc = {.Width = PROBE_SIZE, .Height = PROBE_SIZE, .MipLevels = PROBE_MIPS, .ArraySize = 1, .Format = format,
                                         .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      Texture probe;
      Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
      Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
      if (FAILED(device_->CreateTexture2D(&desc, data.data(), texture.GetAddressOf()))
          || FAILED(device_->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()))) {
        NextRoute(std::format("a probe texture of kind {} could not be made", kind));
        return;
      }
      probe.views.push_back(view);
      probe.define = {.id = 1 + kind, .size = PROBE_SIZE | (PROBE_SIZE << 16u), .mips = PROBE_MIPS, .view_format = static_cast<uint32_t>(format),
                      .flags = (kind == PAGE_DECODED_R8 ? DEFINE_ONE_CHANNEL : 0u)};
      Send(&probe, 0, 0, PROBE_MIPS);
      list_.defines.push_back(probe.define);
      SendRuns(&probe);
    }
  }

  void Send(Texture* texture, uint32_t target, uint32_t next, uint32_t end) {
    texture->sending = true;
    texture->sent_before = false;
    texture->target = target;
    texture->next = next;
    texture->end = end;
    texture->part = 0;
    if (texture->define.id >= FIRST_ID) {
      changed_.push_back(texture->define.id);
    }
  }

  void SendSmallest(Texture* texture) {
    const Define& define = texture->define;
    texture->first = FirstOfMinimum(define.size & 0xFFFFu, define.size >> 16u, define.mips, PAGES[KindOf(define)].unit_texels, unaligned_blocks_);
    Send(texture, texture->first, texture->first, define.mips);
  }

  PageKind KindOf(const Define& define) const {
    if (route_ != ROUTE_DECODED) return FamilyOf(static_cast<DXGI_FORMAT>(define.view_format)).kind;
    return ((define.flags & DEFINE_ONE_CHANNEL) != 0) ? PAGE_DECODED_R8 : PAGE_DECODED_RGBA8;
  }

  // The next place of `size` on a page, shelf by shelf; false: no room this frame, or no page of this kind yet (NextPages).
  bool Place(PageKind kind, Box size, std::array<uint32_t, 2>* place) {
    kinds_wanted_ |= 1u << kind;
    if ((pages_.kinds & (1u << kind)) == 0) return false;
    Shelf shelf = shelves_[kind];
    if (shelf.x + size.width > PAGES[kind].width) {
      shelf = {.y = shelf.y + shelf.height};
    }
    if (size.width > PAGES[kind].width || shelf.y + size.height > PAGES[kind].height) return false;
    *place = {shelf.x, shelf.y};
    shelf.x += size.width;
    shelf.height = std::max(shelf.height, size.height);
    shelves_[kind] = shelf;
    return true;
  }

  // One mip, or a part of it, of `texture` into a page. Before the frame's first one the helper's reads of the last ones are
  // waited for: after a request without a result, or a present, the game's GPU has not done so yet.
  void CopyMip(const Texture& texture, PageKind kind, uint32_t mip, std::array<uint32_t, 2> place, Box size, std::array<uint32_t, 2> part, bool whole) {
    if (!std::exchange(waited_, true)) {
#ifdef RENODX_TW_TEST_HIT_TEXTURES
      if (!test_no_wait_)
#endif
      {
        dlaa_bridge::BeforeSharedWrites(context_);
      }
    }
    const uint32_t width = texture.define.size & 0xFFFFu;
    const uint32_t height = texture.define.size >> 16u;
    const uint32_t unit_texels = PAGES[kind].unit_texels;
    const auto format = static_cast<DXGI_FORMAT>(texture.define.view_format);
    // A copy out of A8 into the R8 page would be dropped without a word: another format group.
    if (route_ == ROUTE_BYTES && format != DXGI_FORMAT_A8_UNORM) {
      const D3D11_BOX box = {part[0] * unit_texels, part[1] * unit_texels, 0, std::min((part[0] + size.width) * unit_texels, Side(width, mip)),
                             std::min((part[1] + size.height) * unit_texels, Side(height, mip)), 1};
      Microsoft::WRL::ComPtr<ID3D11Resource> source;
      Microsoft::WRL::ComPtr<ID3D11Texture2D> source_texture;
      texture.views.front()->GetResource(source.GetAddressOf());
      source.As(&source_texture);
      D3D11_TEXTURE2D_DESC desc = {};
      source_texture->GetDesc(&desc);
      const Source from = (texture.sources.empty() ? Source{} : texture.sources.front());
      context_->CopySubresourceRegion(pages_.pages[kind].texture.Get(), 0, place[0], place[1], 0, source.Get(),
                                      D3D11CalcSubresource(from.base_mip + mip, from.first_layer + texture.layer, desc.MipLevels), (whole ? nullptr : &box));
      return;
    }
    Dispatch((texture.array_view ? DECODE_ARRAY : DECODE), texture.views.front().Get(), pages_.pages[kind].uav.Get(),
             {part[0], part[1], mip, texture.layer, place[0], place[1], size.width, size.height, (IsSrgb(format) ? 1u : 0u) | (format == DXGI_FORMAT_A8_UNORM ? 2u : 0u)}, size);
  }

  enum Pass : uint32_t { DECODE, DECODE_ARRAY, HASH, HASH_UNORM, PASSES };
  void Dispatch(Pass pass, ID3D11ShaderResourceView* source, ID3D11UnorderedAccessView* target, const std::array<uint32_t, 12>& values, Box size) {
    constexpr std::array<std::span<const uint8_t>, PASSES> CODE = {__hit_texture_decode, __hit_texture_decode_array, __hit_texture_hash, __hit_texture_hash_unorm};
    if (!passes_[pass] && FAILED(device_->CreateComputeShader(CODE[pass].data(), CODE[pass].size(), nullptr, passes_[pass].GetAddressOf()))) return;
    if (!constants_) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(values), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      if (FAILED(device_->CreateBuffer(&desc, nullptr, constants_.GetAddressOf()))) return;
    }
    const ComputeBindings<1, 1> bindings(context_);
    context_->UpdateSubresource(constants_.Get(), 0, nullptr, values.data(), 0, 0);
    ID3D11UnorderedAccessView* none = nullptr;
    context_->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
    context_->CSSetShaderResources(0, 1, &source);
    context_->CSSetUnorderedAccessViews(0, 1, &target, nullptr);
    context_->CSSetConstantBuffers(0, 1, constants_.GetAddressOf());
    context_->CSSetShader(passes_[pass].Get(), nullptr, 0);
    context_->Dispatch((size.width + 7) / 8, (size.height + 7) / 8, 1);
  }

  // What `texture` has to send, as far as the pages have room. True: all of it went.
  bool SendRuns(Texture* texture) {
    const PageKind kind = KindOf(texture->define);
    const uint32_t width = texture->define.size & 0xFFFFu;
    const uint32_t height = texture->define.size >> 16u;
    const auto& shape = PAGES[kind];
    const size_t first_run = list_.runs.size();
    const bool from_the_start = !texture->sent_before;
    while (texture->next < texture->end && list_.runs.size() < MAX_RUNS) {
      Run run = {.id = texture->define.id, .version = texture->version, .target_first = static_cast<uint8_t>(texture->target),
                 .first_mip = static_cast<uint8_t>(texture->next)};
      std::array<uint32_t, 2> place = {};
      // Every mip that is left in one box, else the next one alone, else that one in parts.
      const uint32_t left = texture->end - texture->next;
      uint32_t mips = 0;
      for (const uint32_t count : {left, 1u}) {
        const Box box = RunBox(width, height, texture->next, count, shape.unit_texels);
        if (texture->part == 0 && box.width <= shape.width && box.height <= shape.height) {
          mips = count;
          if (Place(kind, box, &place)) break;
          if (count == 1 || left == 1) return Paused(texture);
        }
      }
      const Box mip_units = MipUnits(width, height, texture->next, shape.unit_texels);
      if (mips != 0) {
        run.mips = static_cast<uint8_t>(mips);
        for (uint32_t mip = texture->next; mip < texture->next + mips; ++mip) {
          std::array<uint32_t, 2> inside = {};
          RunBox(width, height, texture->next, mips, shape.unit_texels, mip, &inside);
          CopyMip(*texture, kind, mip, {place[0] + inside[0], place[1] + inside[1]}, MipUnits(width, height, mip, shape.unit_texels), {}, true);
        }
        texture->next += mips;
      } else {
        const uint32_t across = (mip_units.width + shape.width - 1) / shape.width;
        const uint32_t down = (mip_units.height + shape.height - 1) / shape.height;
        const std::array<uint32_t, 2> part = {(texture->part % across) * shape.width, (texture->part / across) * shape.height};
        const Box size = {std::min(mip_units.width - part[0], shape.width), std::min(mip_units.height - part[1], shape.height)};
        if (!Place(kind, size, &place)) return Paused(texture);
        run.mips = 1;
        run.part_x = static_cast<uint16_t>(part[0]);
        run.part_y = static_cast<uint16_t>(part[1]);
        run.part_width = static_cast<uint16_t>(size.width);
        run.part_height = static_cast<uint16_t>(size.height);
        CopyMip(*texture, kind, texture->next, place, size, part, false);
        if (++texture->part == across * down) {
          texture->part = 0;
          ++texture->next;
        }
      }
      run.page_x = static_cast<uint16_t>(place[0]);
      run.page_y = static_cast<uint16_t>(place[1]);
      list_.runs.push_back(run);
    }
    if (texture->next < texture->end) return Paused(texture);
    texture->sending = false;
    if (from_the_start && texture->end == texture->define.mips) {
      for (auto& run : std::span(list_.runs).subspan(first_run)) run.whole_update = 1;
    }
    return true;
  }
  static bool Paused(Texture* texture) {
    texture->sent_before = texture->sent_before || texture->part != 0 || texture->next != texture->target;
    return false;
  }

  void WriteTextures() {
    // A texture is here once for every reason it has; the game's writes and first sights before the helper's wishes.
    std::vector<uint32_t> waiting = std::exchange(changed_, {});
    std::ranges::sort(waiting);
    const auto repeated = std::ranges::unique(waiting);
    waiting.erase(repeated.begin(), repeated.end());
    std::ranges::stable_partition(waiting, [&](uint32_t id) { return textures_[id].state == State::NEW || textures_[id].end == textures_[id].define.mips; });
    uint32_t first_textures = 0;
    list_.every_mask = true;
    for (const uint32_t id : waiting) {
      Texture& texture = textures_[id];
      if (texture.state == State::NEW) {
        const bool counted = !texture.held && (texture.define.flags & DEFINE_KEEP_TOP) == 0;
        if (list_.defines.size() == MAX_DEFINES || list_.runs.size() == MAX_RUNS || (counted && first_textures == MAX_FIRST_TEXTURES)) {
          changed_.push_back(id);
          list_.every_mask = list_.every_mask && (texture.define.flags & DEFINE_KEEP_TOP) == 0;
          continue;
        }
        list_.defines.push_back(texture.define);
        texture.state = State::LIVE;
        // Its smallest mips, unless the helper has some already (Merge brought it back, or it has one role more).
        if (!std::exchange(texture.held, true)) {
          first_textures += counted ? 1u : 0u;
          SendSmallest(&texture);
          changed_.pop_back();
          for (const uint32_t partner : texture.partners) {
            if (!textures_[partner].held) continue;
            for (const Relation& relation : {Relation{id, partner}, Relation{partner, id}}) {
              if (relations_.contains((uint64_t{relation.sampled} << 32u) | relation.related)) new_relations_.push_back(relation);
            }
          }
        }
        if (!texture.content && !texture.hashing) {
          texture.hashing = true;
          hash_queue_.push_back(id);
        }
      }
      if (texture.state == State::LIVE && texture.sending && !SendRuns(&texture)) {
        changed_.push_back(id);
        list_.every_mask = list_.every_mask && ((texture.define.flags & DEFINE_KEEP_TOP) == 0 || texture.end != texture.define.mips);
      }
    }
    Hash();  // room left: the content keys, those begun first
  }

  void Hash() {
    if (!hashes_) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = HASH_SLOTS * 8, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                      .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 4};
      if (FAILED(device_->CreateBuffer(&desc, nullptr, hashes_.GetAddressOf())) || FAILED(device_->CreateUnorderedAccessView(hashes_.Get(), nullptr, hashes_uav_.GetAddressOf()))) {
        hashes_.Reset();
        return;
      }
    }
    for (uint32_t slot = 0; slot < HASH_SLOTS; ++slot) {
      HashJob& job = hash_jobs_[slot];
      if (job.done) continue;
      if (job.id == HIT_TEXTURE_NONE) {
        while (!hash_queue_.empty() && textures_[hash_queue_.front()].state != State::LIVE) {
          textures_[hash_queue_.front()].hashing = false;
          hash_queue_.pop_front();
        }
        if (hash_queue_.empty()) continue;
        job = {.id = hash_queue_.front(), .version = textures_[hash_queue_.front()].version};
        hash_queue_.pop_front();
        constexpr std::array<uint32_t, 2> ZERO = {};
        const D3D11_BOX box = {slot * 8, 0, 0, (slot + 1) * 8, 1, 1};
        context_->UpdateSubresource(hashes_.Get(), 0, &box, ZERO.data(), 0, 0);
      }
      const Texture& texture = textures_[job.id];
      if (texture.state != State::LIVE || texture.version != job.version) {
        // Written meanwhile: from the start, if it is still there.
        if (texture.state == State::LIVE) {
          hash_queue_.push_back(job.id);
        } else {
          textures_[job.id].hashing = false;
        }
        job = {};
        continue;
      }
      const PageKind kind = KindOf(texture.define);
      if ((pages_.kinds & (1u << kind)) == 0) continue;  // its page is on its way (NextPages): the other slots go on
      const auto& shape = PAGES[kind];
      const Box units = MipUnits(texture.define.size & 0xFFFFu, texture.define.size >> 16u, 0, shape.unit_texels);
      const uint32_t across = (units.width + shape.width - 1) / shape.width;
      const uint32_t down = (units.height + shape.height - 1) / shape.height;
      for (; job.next_part < across * down; ++job.next_part) {
        const std::array<uint32_t, 2> part = {(job.next_part % across) * shape.width, (job.next_part / across) * shape.height};
        const Box size = {std::min(units.width - part[0], shape.width), std::min(units.height - part[1], shape.height)};
        std::array<uint32_t, 2> place = {};
        if (!Place(kind, size, &place)) return;
        CopyMip(texture, kind, 0, place, size, part, across * down == 1);
        Dispatch(((kind == PAGE_BGRA8 || kind == PAGE_BGRX8) ? HASH_UNORM : HASH), pages_.pages[kind].srv.Get(), hashes_uav_.Get(),
                 {place[0], place[1], size.width, size.height, part[0], part[1], slot}, size);
      }
      job.done = true;
    }
  }

  // The finished hashes, read back without a wait a few frames later.
  void ReadHashes() {
    for (auto& readback : hash_readbacks_) {
      if (readback.slots.empty()) continue;
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      UINT flags = D3D11_MAP_FLAG_DO_NOT_WAIT;
#ifdef RENODX_TW_TEST_HIT_TEXTURES
      if (test_late_) {
        if (test_late_()) continue;
        flags = 0;
      }
#endif
      if (FAILED(context_->Map(readback.buffer.Get(), 0, D3D11_MAP_READ, flags, &mapped))) continue;
      const auto* values = static_cast<const uint32_t*>(mapped.pData);
      for (const uint32_t slot : std::exchange(readback.slots, {})) {
        const HashJob job = std::exchange(hash_jobs_[slot], {});
        Texture& texture = textures_[job.id];
        texture.hashing = false;
        if (texture.state != State::LIVE) continue;
        if (texture.version != job.version) {
          texture.hashing = true;
          hash_queue_.push_back(job.id);
          continue;
        }
        Merge(job.id, {(uint64_t{values[(slot * 2) + 1]} << 32u) | values[slot * 2], texture.define.view_format, texture.define.size, texture.define.mips});
      }
      context_->Unmap(readback.buffer.Get(), 0);
    }
    std::vector<uint32_t> finished;
    for (uint32_t slot = 0; slot < HASH_SLOTS; ++slot) {
      if (hash_jobs_[slot].done && !hash_jobs_[slot].reading) {
        finished.push_back(slot);
      }
    }
    const auto free = std::ranges::find_if(hash_readbacks_, [](const HashReadback& readback) { return readback.slots.empty(); });
    if (finished.empty() || free == hash_readbacks_.end()) return;
    if (!free->buffer) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = HASH_SLOTS * 8, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      if (FAILED(device_->CreateBuffer(&desc, nullptr, free->buffer.GetAddressOf()))) return;
    }
    context_->CopyResource(free->buffer.Get(), hashes_.Get());
    for (const uint32_t slot : finished) hash_jobs_[slot].reading = true;
    free->slots = std::move(finished);
  }

  // The content of `id` is known. The same bytes, read the same way, under another id: the game made the texture again (or
  // twice). Its draws take that id from now on, whose copy the helper has; this one runs out unused.
  void Merge(uint32_t id, const Content& content) {
    Texture& texture = textures_[id];
    texture.content = content;
    const auto [known, added] = contents_.emplace(content, id);
    if (added || known->second == id) return;
    const uint32_t other_id = known->second;
    Texture& other = textures_[other_id];
    if (other.state == State::FREE || other.content != content) {
      known->second = id;
      return;
    }
    // Layers keep their places beside each other.
    if (texture.layers != 1 || other.layers != 1) return;
    ++merged_;
    AddRole(other_id, texture.define.flags);
    if (other.state == State::RELEASED) {
      other.state = State::NEW;  // defined again: back in the scene
      other.last_used = frame_;
      changed_.push_back(other_id);
    }
    for (const auto& view : texture.views) {
      views_[view.Get()] = other_id;
      other.views.push_back(view);
    }
    for (const Source& source : texture.sources) {
      sources_[source] = other_id;
      other.sources.push_back(source);
      const auto [begin, end] = by_resource_.equal_range(source.texture);
      std::for_each(begin, end, [&](auto& entry) { entry.second = (entry.second == id ? other_id : entry.second); });
    }
    // Its first view and source stay for what is on its way.
    texture.views.resize(1);
    texture.sources.resize(1);
  }

  // Nothing of `id` can be sent any more.
  void Release(uint32_t id) {
    Texture& texture = textures_[id];
    for (const auto& view : texture.views) {
      if (const auto found = views_.find(view.Get()); found != views_.end() && found->second + texture.layer == id) {
        views_.erase(found);
      }
    }
    for (const Source& source : texture.sources) {
      if (const auto found = sources_.find(source); found != sources_.end() && found->second == id) {
        sources_.erase(found);
        const auto [begin, end] = by_resource_.equal_range(source.texture);
        if (const auto entry = std::find_if(begin, end, [id](const auto& candidate) { return candidate.second == id; }); entry != end) by_resource_.erase(entry);
      }
    }
    texture.views.clear();
    texture.sources.clear();
    if (std::exchange(texture.sending, false) && texture.end == texture.define.mips) {
      ForgetContent(&texture);  // its newest bytes have not all gone: the helper's copy is of older ones
    }
    if (!texture.held) {
      // The helper never heard of it.
      Free(id);
      return;
    }
    texture.state = State::RELEASED;
    releases_.push_back(id);
  }

  void Free(uint32_t id) {
    Texture& texture = textures_[id];
    ForgetContent(&texture);
    for (const uint32_t partner : texture.partners) {
      relations_.erase((uint64_t{id} << 32u) | partner);
      relations_.erase((uint64_t{partner} << 32u) | id);
      std::erase(textures_[partner].partners, id);
    }
    texture = {.version = texture.version + 1};
    free_ids_.emplace_back(id, frame_);
  }

  // A new scene, or the device is gone: the last scene's budget says nothing about the next one's. Whoever chooses by it (rt_material_table.hpp
  // GroundSize, already in the loading screen) waits for an answer to a list of the new scene's; the last list's may still come (Fill).
  void ForgetBudget() {
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    if (test_budget_kept_) return;
#endif
    budget_bytes_ = 0;
    budget_after_ = serial_;
  }

  void ReleaseAllUnlocked() {
    for (uint32_t id = FIRST_ID; id < textures_.size(); ++id) {
      if (textures_[id].state == State::NEW || textures_[id].state == State::LIVE) Release(id);
    }
  }

  // The holds nobody needs: a texture whose views only this class still knows (the game let go of it, so no draw can come),
  // or one no draw used for RECENT_FRAMES. A few hundred looked at a frame.
  void LetGo() {
    constexpr uint32_t LOOKED_AT = 512;
    for (uint32_t looked = 0; looked < std::min<size_t>(LOOKED_AT, textures_.size()); ++looked) {
      next_looked_at_ = (next_looked_at_ + 1 < textures_.size() ? next_looked_at_ + 1 : 0);
      const Texture& texture = textures_[next_looked_at_];
      if ((texture.state != State::NEW && texture.state != State::LIVE) || texture.layer != 0) continue;
      const bool only_ours = std::ranges::all_of(texture.views, [&](const auto& view) {
        view->AddRef();
        return view->Release() == texture.layers;
      });
      if (!only_ours && frame_ - texture.last_used <= RECENT_FRAMES) continue;
      if (texture.kept != 0 && frame_ - texture.kept <= KEPT_FRAMES) continue;
      for (uint32_t layer = texture.layers; layer-- > 0;) Release(next_looked_at_ + layer);
    }
    if (by_resource_.empty()) {
      holds_any_.store(false, std::memory_order_relaxed);
      holds_targets_.store(false, std::memory_order_relaxed);
    }
  }

  // `list` never reached the helper's texture manager (its request did not go out, or had no trace): all of it again.
  void Again(const List& list) {
    if (list.probes) {
      probes_sent_ = false;
    }
    for (const Define& define : list.defines) {
      if (define.id < FIRST_ID || textures_[define.id].state != State::LIVE) continue;
      Texture& texture = textures_[define.id];
      texture.state = State::NEW;
      // Whole, also where `list` had none of its bytes (no room on the pages): the list after it, written before this one was
      // known to be lost, may have had them, and the helper takes no bytes for an id it does not know.
      Send(&texture, texture.first, texture.first, texture.define.mips);
    }
    for (const Run& run : list.runs) {
      if (run.id < FIRST_ID) continue;
      Texture& texture = textures_[run.id];
      if (texture.views.empty()) {
        ForgetContent(&texture);  // nobody has these bytes to send again: the helper's copy is of older ones
        continue;
      }
      Send(&texture, texture.first, texture.first, texture.define.mips);
    }
    releases_.insert(releases_.end(), list.releases.begin(), list.releases.end());
    new_relations_.insert(new_relations_.end(), list.relations.begin(), list.relations.end());
  }

  // What the helper said with its last answer (complete: a request's fill comes after it).
  void ReadAnswer() {
    const auto& output = block_->to_addon;
    if (output.session != session_) {
      // A new texture manager (the first, a fresh helper, its device made again): it has nothing.
      const bool first_session = std::exchange(session_, output.session) == 0;
      unaligned_blocks_ = output.unaligned_blocks != 0;
      pages_made_ = false;
      probing_ = false;
      route_known_ = false;
      route_ = ROUTE_NONE;
      sent_ = {};
      list_ = {};
      releases_.clear();
      changed_.clear();
      new_relations_.clear();  // each goes again as its two textures do
      if (!first_session) {
        MasksWanted();  // the first one's wait began with the first Write
      }
      for (uint32_t id = FIRST_ID; id < textures_.size(); ++id) {
        Texture& texture = textures_[id];
        if (texture.state == State::RELEASED) {
          Free(id);
        } else if (texture.state != State::FREE) {
          texture.state = State::NEW;
          texture.held = false;
          texture.sending = false;
          changed_.push_back(id);
        }
      }
      return;
    }
    const List sent = std::exchange(sent_, {});
    if (output.serial != serial_) {
#ifdef RENODX_TW_TEST_HIT_TEXTURES
      ++test_untaken_;
#endif
      ++lists_without_masks_;
      Again(sent);
      return;
    }
    next_open_ = output.next_open;
#ifdef RENODX_TW_TEST_HIT_TEXTURES
    const bool of_this_scene = serial_ != budget_after_ || test_old_answer_;
#else
    const bool of_this_scene = serial_ != budget_after_;
#endif
    if (of_this_scene) {
      budget_bytes_ = output.budget_bytes;
    }
    used_bytes_ = output.used_bytes;
    if (probing_) {
      if (sent.pages_serial != pages_.serial) return;  // an answer about the route before: RGBA8 and R8 are probed on both
      const uint32_t asked = pages_.kinds;
      uint32_t passed = output.probe_passed;
#ifdef RENODX_TW_TEST_HIT_TEXTURES
      if (test_refused_route_ == route_) {
        passed = 0;
      }
#endif
      if ((output.probe_done & asked) != asked) {
        const auto wants = std::span(output.wants).first(std::min(output.want_count, MAX_WANTS));
        if (std::ranges::any_of(wants, [](const Want& want) { return want.id < FIRST_ID; })) {
          probes_sent_ = false;  // no memory for one of them yet, which says nothing of the route: they go again
          ++lists_without_masks_;
          if (++probe_waits_ == PROBE_LISTS) {
            renodx::utils::log::w(std::format("[Total War] Hit materials: not started yet, the helper had no video memory for the first pages in {} lists; it goes on asking.", PROBE_LISTS));
          }
        } else if (++probe_lists_ == PROBE_LISTS) {
          NextRoute(std::format("no answer from the pages of kinds {:#x} in {} lists", asked & ~output.probe_done, PROBE_LISTS));
        }
        return;
      }
      std::string kinds;
      for (uint32_t kind = 0; kind < PAGE_KINDS; ++kind) {
        if ((asked & (1u << kind)) != 0) kinds += std::format(" {}:{}", kind, ((passed & (1u << kind)) != 0 ? "yes" : "no"));
      }
      renodx::utils::log::i(std::format("[Total War] Hit materials: route {}, pages{}.", route_, kinds));
      if ((passed & asked) == asked) {
        probing_ = false;
        route_known_ = true;
        kinds_wanted_ = (route_ == ROUTE_DECODED ? 1u << PAGE_DECODED_R8 : (1u << PAGE_BLOCK_64) | (1u << PAGE_BLOCK_128));
      } else {
        NextRoute("a page's bytes came out different");
      }
      return;
    }
    bool every_mask = sent.every_mask;
    for (const Want& want : std::span(output.wants).first(std::min(output.want_count, MAX_WANTS))) {
      if (want.id >= textures_.size() || !textures_[want.id].held) continue;
      Texture& texture = textures_[want.id];
      const uint32_t mips = texture.define.mips;
      texture.first = want.first_mip;
      if (texture.views.empty()) {
        if (want.held_first == mips) {
          ForgetContent(&texture);  // the helper's copy is not these bytes, and nobody has them to send
        }
        continue;
      }
      every_mask = every_mask && ((texture.define.flags & DEFINE_KEEP_TOP) == 0 || want.held_first != mips);  // no memory for its bytes: again
      const bool whole = texture.sending && texture.end == mips;  // its bytes changed: they go whole, at the new size
      if (whole && texture.target == want.first_mip && want.held_first != mips) continue;
      const uint32_t end = (whole ? mips : want.held_first);
      if (want.first_mip < end) {
        Send(&texture, want.first_mip, want.first_mip, end);
      } else {
        texture.sending = false;
      }
    }
    if (every_mask) {
      masks_there_ = true;
    } else {
      ++lists_without_masks_;
    }
    for (const uint32_t id : std::span(output.forgotten).first(std::min(output.forgotten_count, MAX_FORGOTTEN))) {
      if (id < textures_.size() && textures_[id].state == State::RELEASED) {
        Free(id);
      } else if (id < textures_.size() && textures_[id].state != State::FREE) {
        // Drawn again as the helper let go of it.
        textures_[id].state = State::NEW;
        textures_[id].held = false;
        textures_[id].sending = false;
        changed_.push_back(id);
      }
    }
  }

  void MasksWanted() {
    masks_there_ = false;
    lists_without_masks_ = 0;
    sent_.every_mask = false;
  }

  uint64_t GameBytes() {
    if (!adapter_) {
      Microsoft::WRL::ComPtr<IDXGIDevice> dxgi_device;
      Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
      if (FAILED(device_.As(&dxgi_device)) || FAILED(dxgi_device->GetAdapter(adapter.GetAddressOf())) || FAILED(adapter.As(&adapter_))) return 0;
    }
    DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
    return SUCCEEDED(adapter_->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)) ? info.CurrentUsage : 0;
  }

  void ResetUnlocked() {
    ForgetBudget();
    if (block_ != nullptr) {
      UnmapViewOfFile(std::exchange(block_, nullptr));
    }
    if (mapping_ != nullptr) {
      CloseHandle(std::exchange(mapping_, nullptr));
    }
    textures_.clear();
    views_.clear();
    sources_.clear();
    by_resource_.clear();
    contents_.clear();
    relations_.clear();
    new_relations_.clear();
    refused_formats_.clear();
    changed_.clear();
    releases_.clear();
    free_ids_.clear();
    hash_queue_.clear();
    hash_jobs_ = {};
    hash_readbacks_ = {};
    hashes_.Reset();
    hashes_uav_.Reset();
    constants_.Reset();
    passes_ = {};
    ClosePages();
    adapter_.Reset();
    device_.Reset();
    list_ = {};
    sent_ = {};
    list_ready_ = false;
    held_back_ = false;
    pages_made_ = false;
    probing_ = false;
    route_known_ = false;
    route_ = ROUTE_NONE;
    session_ = 0;
    MasksWanted();
  }

  struct HashReadback {
    Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
    std::vector<uint32_t> slots;
  };

  mutable std::shared_mutex mutex_;  // draws are captured on more than one thread
  Microsoft::WRL::ComPtr<ID3D11Device> device_;
  Microsoft::WRL::ComPtr<IDXGIAdapter3> adapter_;
  ID3D11DeviceContext* context_ = nullptr;  // Write's
  HANDLE mapping_ = nullptr;
  Block* block_ = nullptr;
  uint32_t session_ = 0;
  uint32_t serial_ = 0;
  uint32_t epoch_ = 0;
  uint64_t out_value_ = 0;  // the last list's request, and the fence that value is of; kept over a Reset
  Microsoft::WRL::ComPtr<ID3D11Fence> out_fence_;
  uint32_t frame_ = 1;  // 0: never (Texture::kept)
  bool written_ = false;  // Write ran since the last present
  bool unaligned_blocks_ = false;

  uint32_t route_ = ROUTE_NONE;
  bool route_known_ = false;
  bool pages_made_ = false;
  bool probing_ = false;
  bool probes_sent_ = false;
  uint32_t probe_lists_ = 0;  // read since then
  uint32_t probe_waits_ = 0;  // those that said there was no memory for a probe
  PageSet pages_;
  std::optional<PageSet> next_pages_;  // until the helper has them open too
  uint32_t last_serial_ = 0;           // of any pages
  uint32_t kinds_wanted_ = 0;          // bits 1 << PageKind: a texture asked for a place on such a page
  uint32_t next_asked_ = 0;            // the kinds a next set was made for, or could not be
  uint32_t next_lists_ = 0;            // since then
  bool next_late_logged_ = false;
  uint32_t next_open_ = 0;             // the helper's word
  std::array<Shelf, PAGE_KINDS> shelves_;
  bool waited_ = false;

  std::vector<Texture> textures_;  // by id
  std::unordered_map<ID3D11ShaderResourceView*, uint32_t> views_;
  std::unordered_map<Source, uint32_t, SourceHash> sources_;
  std::atomic_bool holds_any_ = false;      // by_resource_ has any (cleared at a LetGo that finds none)
  std::atomic_bool holds_targets_ = false;  // ... and any with a render target's or UAV's bind flag
  std::unordered_multimap<ID3D11Resource*, uint32_t> by_resource_;
  std::unordered_map<ID3D11Resource*, uint32_t> writes_;  // Version; never erased: its callers compare across a Reset
  std::unordered_map<Content, uint32_t, ContentHash> contents_;
  std::unordered_set<uint64_t> relations_;
  std::vector<Relation> new_relations_;
  std::unordered_set<uint32_t> refused_formats_;
  std::vector<uint32_t> changed_;
  std::vector<uint32_t> releases_;
  std::deque<std::pair<uint32_t, uint32_t>> free_ids_;  // the frame it came free
  size_t next_looked_at_ = 0;
  List list_;
  List sent_;
  bool list_ready_ = false;
  bool masks_there_ = false;          // MasksOnTheirWay
  uint32_t lists_without_masks_ = 0;  // since they were wanted: those without a block or memory, not taken, or that left one behind
  bool held_back_ = false;  // list_ is whole and did not go: the last one may not be read yet
  uint64_t budget_bytes_ = 0;
  uint32_t budget_after_ = 0;  // the last list of the scene before: no answer to it gives a budget
  uint64_t used_bytes_ = 0;
  uint64_t merged_ = 0;

  std::array<Microsoft::WRL::ComPtr<ID3D11ComputeShader>, PASSES> passes_;
  Microsoft::WRL::ComPtr<ID3D11Buffer> constants_;
  Microsoft::WRL::ComPtr<ID3D11Buffer> hashes_;
  Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> hashes_uav_;
  std::array<HashJob, HASH_SLOTS> hash_jobs_;
  std::array<HashReadback, 3> hash_readbacks_;
  std::deque<uint32_t> hash_queue_;
};

}  // namespace twattila::hit_textures
