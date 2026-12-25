/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include <d3d11.h>
#include <windows.h>
#include <include/reshade.hpp>

#include "../../utils/log.hpp"

// CPU copy of the game's constant-buffer uploads (UpdateSubresource, Map/Unmap,
// initial data), limited to the buffer sizes the temporal pass binds and to the
// bytes it reads. It replaces the GPU readback wait. Map events do not say which
// context wrote, so the adapter trusts it only after it matched exact readbacks
// and keeps checking it without waiting.
namespace talesofarise::dlss::constants {

// The add-on's log prefix for the constants' lines (here and constant_readback.hpp); set before Use.
inline const char* log_tag = "[Tales AA constants]";

// Texture mip bias for DLSS upscaling (UE 4.21 biases material textures only for its own temporal upscaling): mapped
// uploads whose ViewSizeAndInvSize is the main view's get `bias` added to MaterialTextureMipBias (.x) before the GPU reads
// them (the game's own, r.MipMapLODBias, stays under it).
struct ViewMipBias {
  uint32_t size_vector = 0;  // the View uniform buffer's ViewSizeAndInvSize
  uint32_t bias_vector = 0;  // its MaterialTextureMipBias
  uint32_t width = 0;        // the main view's size; 0: off
  uint32_t height = 0;
  float bias = 0.f;
};

// A kept buffer's bytes from one upload to the next (Keep): never written again while somebody holds them.
class Contents {
 public:
  explicit Contents(uint32_t size) : blocks_((size + sizeof(Block) - 1) / sizeof(Block)), size_(size) {}
  [[nodiscard]] std::span<std::byte> Bytes() { return {blocks_.front().bytes.data(), size_}; }
  [[nodiscard]] std::span<const std::byte> Bytes() const { return {blocks_.front().bytes.data(), size_}; }

 private:
  // As mapped memory lies: the game may write it with aligned or streaming stores.
  struct alignas(64) Block {
    std::array<std::byte, 64> bytes;
  };
  std::vector<Block> blocks_;
  uint32_t size_;
};

// How the kept buffers were written, counted only while `counting` (SetCounting).
struct KeptWrites {
  uint32_t discard_maps = 0;
  uint32_t other_maps = 0;
  uint32_t updates = 0;
  uint32_t partial_updates = 0;
};

namespace internal {

constexpr uint32_t MAX_BUFFER_BYTES = 64 * 1024;
// Larger offsets suggest a ring buffer; its many small writes are not copied.
constexpr uint32_t MAX_NEEDED_BYTES = 16 * 1024;

struct Snapshot {
  std::vector<std::byte> bytes;  // first `needed` bytes of the buffer
  uint32_t valid_begin = 0;      // one valid byte range
  uint32_t valid_end = 0;
  std::byte* mapping = nullptr;
  uint32_t byte_width = 0;
};

inline std::mutex mutex;
inline std::unordered_map<ID3D11Buffer*, Snapshot> buffers;
// Watched buffers: ByteWidth (bits 0-31), D3D11_USAGE (32-39) and bytes read
// from the start (40-63). Usage keeps UpdateSubresource buffers apart from
// Map-written ones of the same size.
inline std::array<std::atomic<uint64_t>, 8> watched = {};
// Any entry in `watched`: until then every event returns at once (no GetDesc, no lock).
inline std::atomic_bool watching = false;
// Upscaling Details' counts (CopiedBytes, BiasedUploads), counted only while `counting` (SetCounting: the panel drawn).
inline std::atomic_bool counting = false;
inline std::atomic<uint64_t> copied_bytes = 0;
inline ViewMipBias view_mip_bias;  // under `mutex`
inline std::atomic<uint64_t> biased_uploads = 0;
// Watched buffers mapped on this thread; every other Unmap returns without locking.
inline thread_local std::array<ID3D11Buffer*, 4> open_maps = {};

// The buffers kept one by one, whatever their size (Keep), under `mutex`.
struct KeptBuffer {
  std::shared_ptr<Contents> contents;  // null: not known (no upload seen since Keep, a copy on the card, a map without discard)
  std::byte* mapping = nullptr;        // the card's memory while the game writes `contents` in its place
  uint32_t byte_width = 0;
};
inline std::unordered_map<ID3D11Buffer*, KeptBuffer> kept_buffers;
inline KeptWrites kept_writes;
inline std::atomic_bool keeping = false;  // any entry in `kept_buffers`

// A kept buffer's bytes for a whole upload: the last ones' room where nobody holds them, else new.
inline std::byte* NextContents(KeptBuffer* kept) {
  if (kept->contents == nullptr || kept->contents.use_count() != 1) {
    kept->contents = std::make_shared<Contents>(kept->byte_width);
  }
  return kept->contents->Bytes().data();
}

// The card's memory is written, never read [Microsoft: ID3D11DeviceContext::Map, "don't read from a subresource mapped for
// writing"]: a discard map hands the game a room of ours, which its Unmap copies there. True: a kept buffer.
inline bool OnMapKept(ID3D11Buffer* buffer, uint64_t offset, reshade::api::map_access access, void** data) {
  const std::lock_guard lock(mutex);
  const auto entry = kept_buffers.find(buffer);
  if (entry == kept_buffers.end()) return false;
  auto& kept = entry->second;
  const bool whole = access == reshade::api::map_access::write_discard && offset == 0 && data != nullptr && *data != nullptr;
  if (counting.load(std::memory_order_relaxed)) {
    ++(whole ? kept_writes.discard_maps : kept_writes.other_maps);
  }
  if (whole) {
    kept.mapping = static_cast<std::byte*>(*data);
    *data = NextContents(&kept);
  } else {
    kept.contents.reset();
  }
  return true;
}

inline bool OnUnmapKept(ID3D11Buffer* buffer) {
  const std::lock_guard lock(mutex);
  const auto entry = kept_buffers.find(buffer);
  if (entry == kept_buffers.end()) return false;
  auto& kept = entry->second;
  if (kept.mapping != nullptr) {
    std::memcpy(std::exchange(kept.mapping, nullptr), kept.contents->Bytes().data(), kept.byte_width);
  }
  return true;
}

inline bool OnUpdateKept(ID3D11Buffer* buffer, const void* data, uint64_t offset, uint64_t size) {
  const std::lock_guard lock(mutex);
  const auto entry = kept_buffers.find(buffer);
  if (entry == kept_buffers.end()) return false;
  auto& kept = entry->second;
  const uint64_t count = std::min<uint64_t>(size, kept.byte_width - std::min<uint64_t>(offset, kept.byte_width));
  const bool whole = offset == 0 && count == kept.byte_width;
  if (counting.load(std::memory_order_relaxed)) {
    ++(whole ? kept_writes.updates : kept_writes.partial_updates);
  }
  if (data == nullptr) {
    kept.contents.reset();
  } else if (whole) {
    std::memcpy(NextContents(&kept), data, kept.byte_width);
  } else if (kept.contents != nullptr) {
    // The rest stays as it was, in the same room or a new one.
    if (kept.contents.use_count() != 1) {
      kept.contents = std::make_shared<Contents>(*kept.contents);
    }
    std::memcpy(kept.contents->Bytes().data() + offset, data, static_cast<size_t>(count));
  }
  return true;
}

constexpr uint64_t Key(uint32_t byte_width, D3D11_USAGE usage) {
  return byte_width | (uint64_t{static_cast<uint8_t>(usage)} << 32);
}

// D3D11 resources are not ReShade proxies; the handle is the game's pointer.
inline ID3D11Buffer* Buffer(reshade::api::resource resource) {
  return reinterpret_cast<ID3D11Buffer*>(resource.handle);
}

// Bytes to keep for a watched constant buffer, else 0.
inline uint32_t Needed(ID3D11Buffer* buffer, uint32_t* byte_width = nullptr) {
  if (buffer == nullptr) return 0;
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  if (byte_width != nullptr) *byte_width = desc.ByteWidth;
  if ((desc.BindFlags & D3D11_BIND_CONSTANT_BUFFER) == 0) return 0;
  const uint64_t key = Key(desc.ByteWidth, desc.Usage);
  for (const auto& entry : watched) {
    const uint64_t value = entry.load(std::memory_order_relaxed);
    if (value != 0 && (value & 0xFFFFFFFFFFull) == key) return std::min(static_cast<uint32_t>(value >> 40), desc.ByteWidth);
  }
  return 0;
}

inline void OnInitResource(reshade::api::device*, const reshade::api::resource_desc& desc,
                           const reshade::api::subresource_data* initial_data, reshade::api::resource_usage,
                           reshade::api::resource resource) {
  if (!watching.load(std::memory_order_relaxed)) return;
  if (desc.type != reshade::api::resource_type::buffer || desc.buffer.size > MAX_BUFFER_BYTES
      || (desc.usage & reshade::api::resource_usage::constant_buffer) == 0) return;
  const uint32_t needed = Needed(Buffer(resource));
  if (needed == 0) return;
  const std::lock_guard lock(mutex);
  auto& snapshot = buffers[Buffer(resource)];
  snapshot = {.bytes = std::vector<std::byte>(needed)};
  if (initial_data != nullptr && initial_data->data != nullptr) {
    std::memcpy(snapshot.bytes.data(), initial_data->data, needed);
    snapshot.valid_end = needed;
    if (counting.load(std::memory_order_relaxed)) copied_bytes.fetch_add(needed, std::memory_order_relaxed);
  }
}

inline void OnMapBufferRegion(reshade::api::device*, reshade::api::resource resource, uint64_t offset, uint64_t,
                              reshade::api::map_access access, void** data) {
  if (keeping.load(std::memory_order_relaxed) && access != reshade::api::map_access::read_only
      && OnMapKept(Buffer(resource), offset, access, data)) {
    return;
  }
  if (!watching.load(std::memory_order_relaxed) || access == reshade::api::map_access::read_only) return;
  auto* buffer = Buffer(resource);
  uint32_t byte_width = 0;
  const uint32_t needed = Needed(buffer, &byte_width);
  if (needed == 0) return;
  // Copied at unmap. A discard map renames the buffer; other maps keep its contents.
  const auto slot = std::ranges::find(open_maps, nullptr);
  const bool tracked = offset == 0 && data != nullptr && slot != open_maps.end();
  if (tracked) *slot = buffer;
  const std::lock_guard lock(mutex);
  auto& snapshot = buffers[buffer];
  snapshot.bytes.resize(needed);
  snapshot.mapping = tracked ? static_cast<std::byte*>(*data) : nullptr;
  snapshot.byte_width = byte_width;
  snapshot.valid_begin = 0;
  snapshot.valid_end = 0;
}

inline void OnUnmapBufferRegion(reshade::api::device*, reshade::api::resource resource) {
  if (keeping.load(std::memory_order_relaxed) && OnUnmapKept(Buffer(resource))) return;
  const auto slot = std::ranges::find(open_maps, Buffer(resource));
  if (slot == open_maps.end()) return;
  *slot = nullptr;
  const std::lock_guard lock(mutex);
  const auto entry = buffers.find(Buffer(resource));
  if (entry == buffers.end() || entry->second.mapping == nullptr) return;
  auto& snapshot = entry->second;
  // Called before the native Unmap, while the pointer is still valid.
  std::memcpy(snapshot.bytes.data(), snapshot.mapping, snapshot.bytes.size());
  if (const auto& edit = view_mip_bias; edit.width != 0 && snapshot.bytes.size() >= (edit.size_vector + 1) * 16
                                        && snapshot.byte_width >= (edit.bias_vector + 1) * 16) {
    std::array<float, 4> view_size = {};
    std::memcpy(view_size.data(), snapshot.bytes.data() + edit.size_vector * 16, sizeof(view_size));
    if (view_size[0] == static_cast<float>(edit.width) && view_size[1] == static_cast<float>(edit.height)
        && std::abs(view_size[0] * view_size[2] - 1.f) < 1e-3f && std::abs(view_size[1] * view_size[3] - 1.f) < 1e-3f) {
      float game_bias;
      std::memcpy(&game_bias, snapshot.mapping + edit.bias_vector * 16, sizeof(game_bias));
      game_bias += edit.bias;
      std::memcpy(snapshot.mapping + edit.bias_vector * 16, &game_bias, sizeof(game_bias));
      if (counting.load(std::memory_order_relaxed)) biased_uploads.fetch_add(1, std::memory_order_relaxed);
    }
  }
  snapshot.mapping = nullptr;
  snapshot.valid_end = static_cast<uint32_t>(snapshot.bytes.size());
  if (counting.load(std::memory_order_relaxed)) copied_bytes.fetch_add(snapshot.bytes.size(), std::memory_order_relaxed);
}

// ReShade reports this for the immediate context only (deferred ones use update_buffer_region_command).
inline bool OnUpdateBufferRegion(reshade::api::device*, const void* data, reshade::api::resource resource,
                                 uint64_t offset, uint64_t size) {
  if (keeping.load(std::memory_order_relaxed) && OnUpdateKept(Buffer(resource), data, offset, size)) return false;
  if (!watching.load(std::memory_order_relaxed)) return false;
  auto* buffer = Buffer(resource);
  const uint32_t needed = Needed(buffer);
  if (needed == 0) return false;
  const std::lock_guard lock(mutex);
  auto& snapshot = buffers[buffer];
  snapshot.bytes.resize(needed);
  snapshot.mapping = nullptr;
  if (offset >= needed) return false;
  const auto begin = static_cast<uint32_t>(offset);
  const auto end = static_cast<uint32_t>(size == UINT64_MAX ? needed : std::min<uint64_t>(offset + size, needed));
  if (data == nullptr) {
    snapshot.valid_begin = 0;
    snapshot.valid_end = 0;
    return false;
  }
  std::memcpy(snapshot.bytes.data() + begin, data, end - begin);
  if (counting.load(std::memory_order_relaxed)) copied_bytes.fetch_add(end - begin, std::memory_order_relaxed);
  // Keep one range: merge when touching, else keep only the new bytes.
  if (snapshot.valid_end > snapshot.valid_begin && begin <= snapshot.valid_end && end >= snapshot.valid_begin) {
    snapshot.valid_begin = std::min(snapshot.valid_begin, begin);
    snapshot.valid_end = std::max(snapshot.valid_end, end);
  } else {
    snapshot.valid_begin = begin;
    snapshot.valid_end = end;
  }
  return false;
}

// GPU-side copies into a watched buffer are not visible on the CPU.
inline void Invalidate(reshade::api::resource resource) {
  if (keeping.load(std::memory_order_relaxed)) {
    const std::lock_guard lock(mutex);
    if (const auto kept = kept_buffers.find(Buffer(resource)); kept != kept_buffers.end()) {
      kept->second.contents.reset();
    }
  }
  if (!watching.load(std::memory_order_relaxed)) return;
  const std::lock_guard lock(mutex);
  const auto entry = buffers.find(Buffer(resource));
  if (entry == buffers.end()) return;
  entry->second.valid_begin = 0;
  entry->second.valid_end = 0;
}

inline bool OnCopyResource(reshade::api::command_list*, reshade::api::resource, reshade::api::resource destination) {
  Invalidate(destination);
  return false;
}

inline bool OnCopyBufferRegion(reshade::api::command_list*, reshade::api::resource, uint64_t,
                               reshade::api::resource destination, uint64_t, uint64_t) {
  Invalidate(destination);
  return false;
}

inline void OnDestroyResource(reshade::api::device*, reshade::api::resource resource) {
  if (!watching.load(std::memory_order_relaxed) && !keeping.load(std::memory_order_relaxed)) return;
  const std::lock_guard lock(mutex);
  kept_buffers.erase(Buffer(resource));
  buffers.erase(Buffer(resource));
}

inline void OnDestroyDevice(reshade::api::device*) {
  const std::lock_guard lock(mutex);
  buffers.clear();
  kept_buffers.clear();
  keeping.store(false, std::memory_order_relaxed);
}

}  // namespace internal

// Keeps the first `needed_bytes` of every constant buffer like `buffer` from now on.
inline void Watch(ID3D11Buffer* buffer, uint32_t needed_bytes) {
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  if (desc.ByteWidth == 0 || desc.ByteWidth > internal::MAX_BUFFER_BYTES
      || needed_bytes == 0 || needed_bytes > internal::MAX_NEEDED_BYTES) return;
  const uint64_t key = internal::Key(desc.ByteWidth, desc.Usage);
  for (auto& entry : internal::watched) {
    uint64_t value = entry.load();
    while (value == 0 || (value & 0xFFFFFFFFFFull) == key) {
      const uint64_t needed = std::max<uint64_t>(value >> 40, needed_bytes);
      if (value != 0 && needed == (value >> 40)) return;
      if (entry.compare_exchange_weak(value, (needed << 40) | key)) {
        internal::watching.store(true, std::memory_order_relaxed);
        renodx::utils::log::i(log_tag, " Copying uploads of ", desc.ByteWidth, "-byte constant buffers (usage ",
                              static_cast<uint32_t>(desc.Usage), ", CPU access ", renodx::utils::log::AsHex(desc.CPUAccessFlags),
                              "), first ", needed, " bytes.");
        return;
      }
    }
  }
  static std::atomic_bool full_logged = false;
  if (!full_logged.exchange(true, std::memory_order_relaxed)) {
    renodx::utils::log::w(log_tag, " All ", internal::watched.size(), " places are taken: ", desc.ByteWidth, "-byte constant buffers (usage ",
                          static_cast<uint32_t>(desc.Usage), ") are not copied.");
  }
}

// Bytes [byte_offset, byte_offset + destination.size()) of the latest upload.
inline bool Read(ID3D11Buffer* buffer, uint64_t byte_offset, std::span<std::byte> destination) {
  const std::lock_guard lock(internal::mutex);
  const auto entry = internal::buffers.find(buffer);
  if (entry == internal::buffers.end()) return false;
  const auto& snapshot = entry->second;
  if (snapshot.mapping != nullptr || byte_offset < snapshot.valid_begin
      || byte_offset + destination.size() > snapshot.valid_end) return false;
  std::memcpy(destination.data(), snapshot.bytes.data() + byte_offset, destination.size());
  return true;
}

// `buffer`'s bytes as the card has them, every upload from the first call on kept whole; null: none seen yet, or written in a way
// that isn't followed. By buffer, not by size as Watch: never for one whose mapped pointer another hook holds (what it writes at
// Unmap would be lost).
inline std::shared_ptr<const Contents> Keep(ID3D11Buffer* buffer) {
  const std::lock_guard lock(internal::mutex);
  const auto [entry, added] = internal::kept_buffers.try_emplace(buffer);
  auto& kept = entry->second;
  if (added) {
    D3D11_BUFFER_DESC desc = {};
    buffer->GetDesc(&desc);
    kept.byte_width = desc.ByteWidth;
    internal::keeping.store(true, std::memory_order_relaxed);
  }
  if (kept.mapping != nullptr) return nullptr;
  return kept.contents;
}

// Every kept buffer let go (their holders keep the bytes). One the game has mapped stays until its Unmap has copied it.
inline void DropKept() {
  if (!internal::keeping.load(std::memory_order_relaxed)) return;
  const std::lock_guard lock(internal::mutex);
  std::erase_if(internal::kept_buffers, [](const auto& entry) {
    const auto& [buffer, kept] = entry;
    return kept.mapping == nullptr;
  });
  internal::keeping.store(!internal::kept_buffers.empty(), std::memory_order_relaxed);
}

// The kept buffers' writes counted since the last call.
inline KeptWrites TakeKeptWrites() {
  const std::lock_guard lock(internal::mutex);
  return std::exchange(internal::kept_writes, {});
}

// The counts below grow only while counting is on: on at each draw of the panel that shows them (Upscaling Details), off at
// each present after its counts were read, so a closed panel costs no counter (the overlay draws after the present event).
inline void SetCounting(bool on) {
  internal::counting.store(on, std::memory_order_relaxed);
}

inline bool Counting() {
  return internal::counting.load(std::memory_order_relaxed);
}

inline uint64_t CopiedBytes() {
  return internal::copied_bytes.load(std::memory_order_relaxed);
}

// From now on (width 0: off). Applies to buffers already watched (the TAA's View).
inline void SetViewMipBias(const ViewMipBias& value) {
  const std::lock_guard lock(internal::mutex);
  internal::view_mip_bias = value;
}

inline uint64_t BiasedUploads() {
  return internal::biased_uploads.load(std::memory_order_relaxed);
}

inline void Use(DWORD reason) {
  switch (reason) {
    case DLL_PROCESS_ATTACH:
      reshade::register_event<reshade::addon_event::init_resource>(internal::OnInitResource);
      reshade::register_event<reshade::addon_event::map_buffer_region>(internal::OnMapBufferRegion);
      reshade::register_event<reshade::addon_event::unmap_buffer_region>(internal::OnUnmapBufferRegion);
      reshade::register_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateBufferRegion);
      reshade::register_event<reshade::addon_event::copy_resource>(internal::OnCopyResource);
      reshade::register_event<reshade::addon_event::copy_buffer_region>(internal::OnCopyBufferRegion);
      reshade::register_event<reshade::addon_event::destroy_resource>(internal::OnDestroyResource);
      reshade::register_event<reshade::addon_event::destroy_device>(internal::OnDestroyDevice);
      break;
    case DLL_PROCESS_DETACH:
      reshade::unregister_event<reshade::addon_event::init_resource>(internal::OnInitResource);
      reshade::unregister_event<reshade::addon_event::map_buffer_region>(internal::OnMapBufferRegion);
      reshade::unregister_event<reshade::addon_event::unmap_buffer_region>(internal::OnUnmapBufferRegion);
      reshade::unregister_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateBufferRegion);
      reshade::unregister_event<reshade::addon_event::copy_resource>(internal::OnCopyResource);
      reshade::unregister_event<reshade::addon_event::copy_buffer_region>(internal::OnCopyBufferRegion);
      reshade::unregister_event<reshade::addon_event::destroy_resource>(internal::OnDestroyResource);
      reshade::unregister_event<reshade::addon_event::destroy_device>(internal::OnDestroyDevice);
      {
        const std::lock_guard lock(internal::mutex);
        internal::buffers.clear();
        internal::kept_buffers.clear();
      }
      internal::keeping.store(false);
      for (auto& entry : internal::watched) entry.store(0);
      internal::watching.store(false);
      break;
  }
}

}  // namespace talesofarise::dlss::constants
