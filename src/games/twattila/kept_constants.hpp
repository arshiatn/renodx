/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

// Constant buffers kept one by one, whatever their size: every upload whole and in a room of its own while somebody holds it, for a second
// place of a thing with last frame's constants (Divinity's object_motion.hpp). A game's constant mirror (constant_mirror.hpp) hands its
// events on, the kept path first.
namespace twattila::kept_constants {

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

// How the kept buffers were written, counted only while asked for.
struct Writes {
  uint32_t discard_maps = 0;
  uint32_t other_maps = 0;
  uint32_t updates = 0;
  uint32_t partial_updates = 0;
};

// What an event's buffer is: not kept, kept, or kept as a view (its uploads are cameras too).
enum class Kind : uint8_t { NONE, BYTES, VIEW };
constexpr size_t KINDS = 3;

namespace internal {

struct KeptBuffer {
  std::shared_ptr<Contents> contents;  // null: not known (no upload seen since Keep, a copy on the card, a map without discard)
  std::byte* mapping = nullptr;        // the card's memory while the game writes `contents` in its place
  uint32_t byte_width = 0;
  bool view = false;

  // The bytes for a whole upload: the last ones' room where nobody holds them, else new.
  std::byte* NextContents() {
    if (contents == nullptr || contents.use_count() != 1) {
      contents = std::make_shared<Contents>(byte_width);
    }
    return contents->Bytes().data();
  }

  [[nodiscard]] Kind GetKind() const { return (view ? Kind::VIEW : Kind::BYTES); }
};

struct State {
  std::mutex mutex;
  std::unordered_map<ID3D11Buffer*, KeptBuffer> buffers;
  std::array<Writes, KINDS> writes;  // by Kind
  // Any entry in `buffers`.
  std::atomic_bool keeping = false;
  // One bit an address, set before its entry stands and cleared only once no buffer is kept: a game writes thousands of constant buffers a frame,
  // and those that are not kept take no lock.
  std::array<std::atomic<uint64_t>, 4> filter = {};
};
inline State state;

struct FilterPlace {
  size_t word = 0;
  uint64_t bit = 0;
};

inline FilterPlace GetFilterPlace(ID3D11Buffer* buffer) {
  const uint64_t place = (reinterpret_cast<uint64_t>(buffer) * 0x9E3779B97F4A7C15ull) >> 56;
  return {.word = static_cast<size_t>(place >> 6), .bit = uint64_t{1} << (place & 63)};
}

// Caller holds the lock.
inline void ForgetFilter() {
  if (!state.buffers.empty()) return;
  state.keeping.store(false, std::memory_order_relaxed);
  for (auto& word : state.filter) word.store(0, std::memory_order_relaxed);
}

}  // namespace internal

// Whether `buffer` may be kept, without the lock.
inline bool MayKeep(ID3D11Buffer* buffer) {
  if (!internal::state.keeping.load(std::memory_order_relaxed)) return false;
  const auto place = internal::GetFilterPlace(buffer);
  return (internal::state.filter[place.word].load(std::memory_order_relaxed) & place.bit) != 0;
}

// The card's memory is written, never read [Microsoft: ID3D11DeviceContext::Map, "don't read from a subresource mapped for
// writing"]: a discard map hands the game a room of ours, which its Unmap copies there.
inline Kind OnMap(ID3D11Buffer* buffer, uint64_t offset, reshade::api::map_access access, void** data, bool counting) {
  if (access == reshade::api::map_access::read_only || !MayKeep(buffer)) return Kind::NONE;
  auto& state = internal::state;
  const std::lock_guard lock(state.mutex);
  const auto entry = state.buffers.find(buffer);
  if (entry == state.buffers.end()) return Kind::NONE;
  auto& kept = entry->second;
  const bool whole = access == reshade::api::map_access::write_discard && offset == 0 && data != nullptr && *data != nullptr;
  if (counting) {
    Writes& writes = state.writes[static_cast<size_t>(kept.GetKind())];
    ++(whole ? writes.discard_maps : writes.other_maps);
  }
  if (whole) {
    kept.mapping = static_cast<std::byte*>(*data);
    *data = kept.NextContents();
  } else {
    kept.contents.reset();
  }
  return kept.GetKind();
}

// Before the native Unmap, while the card's memory is still mapped.
inline Kind OnUnmap(ID3D11Buffer* buffer) {
  if (!MayKeep(buffer)) return Kind::NONE;
  auto& state = internal::state;
  const std::lock_guard lock(state.mutex);
  const auto entry = state.buffers.find(buffer);
  if (entry == state.buffers.end()) return Kind::NONE;
  auto& kept = entry->second;
  if (kept.mapping != nullptr) {
    std::memcpy(std::exchange(kept.mapping, nullptr), kept.contents->Bytes().data(), kept.byte_width);
  }
  return kept.GetKind();
}

inline Kind OnUpdate(ID3D11Buffer* buffer, const void* data, uint64_t offset, uint64_t size, bool counting) {
  if (!MayKeep(buffer)) return Kind::NONE;
  auto& state = internal::state;
  const std::lock_guard lock(state.mutex);
  const auto entry = state.buffers.find(buffer);
  if (entry == state.buffers.end()) return Kind::NONE;
  auto& kept = entry->second;
  const uint64_t count = std::min<uint64_t>(size, kept.byte_width - std::min<uint64_t>(offset, kept.byte_width));
  const bool whole = offset == 0 && count == kept.byte_width;
  if (counting) {
    Writes& writes = state.writes[static_cast<size_t>(kept.GetKind())];
    ++(whole ? writes.updates : writes.partial_updates);
  }
  if (data == nullptr) {
    kept.contents.reset();
  } else if (whole) {
    std::memcpy(kept.NextContents(), data, kept.byte_width);
  } else if (kept.contents != nullptr) {
    // The rest stays as it was, in the same room or a new one.
    if (kept.contents.use_count() != 1) {
      kept.contents = std::make_shared<Contents>(*kept.contents);
    }
    std::memcpy(kept.contents->Bytes().data() + offset, data, static_cast<size_t>(count));
  }
  return kept.GetKind();
}

// A copy on the card into `buffer`: its bytes are no longer known.
inline void OnCopy(ID3D11Buffer* buffer) {
  if (!MayKeep(buffer)) return;
  const std::lock_guard lock(internal::state.mutex);
  if (const auto entry = internal::state.buffers.find(buffer); entry != internal::state.buffers.end()) {
    entry->second.contents.reset();
  }
}

inline void OnDestroy(ID3D11Buffer* buffer) {
  if (!MayKeep(buffer)) return;
  const std::lock_guard lock(internal::state.mutex);
  internal::state.buffers.erase(buffer);
  internal::ForgetFilter();
}

// The device or the module goes: every entry, mapped ones too.
inline void Clear() {
  const std::lock_guard lock(internal::state.mutex);
  internal::state.buffers.clear();
  internal::ForgetFilter();
}

// `buffer`'s bytes as the card has them, every upload from the first call on kept whole; null: none seen yet, or written in a way
// that isn't followed. Never for a buffer whose mapped pointer another hook holds and writes through (what it writes at Unmap would
// be lost). `view`: its uploads are a camera's (Kind::VIEW).
inline std::shared_ptr<const Contents> Keep(ID3D11Buffer* buffer, bool view = false) {
  auto& state = internal::state;
  const std::lock_guard lock(state.mutex);
  const auto place = internal::GetFilterPlace(buffer);
  state.filter[place.word].fetch_or(place.bit, std::memory_order_relaxed);
  const auto [entry, added] = state.buffers.try_emplace(buffer);
  auto& kept = entry->second;
  if (added) {
    D3D11_BUFFER_DESC desc = {};
    buffer->GetDesc(&desc);
    kept.byte_width = desc.ByteWidth;
    kept.view = view;
    state.keeping.store(true, std::memory_order_relaxed);
  }
  if (kept.mapping != nullptr) return nullptr;
  return kept.contents;
}

// Every kept buffer let go (their holders keep the bytes). One the game has mapped stays until its Unmap has copied it.
inline void Drop() {
  if (!internal::state.keeping.load(std::memory_order_relaxed)) return;
  const std::lock_guard lock(internal::state.mutex);
  std::erase_if(internal::state.buffers, [](const auto& entry) {
    const auto& [buffer, kept] = entry;
    return kept.mapping == nullptr;
  });
  internal::ForgetFilter();
}

// The writes of the kept buffers of `kind` counted since the last call.
inline Writes TakeWrites(Kind kind = Kind::BYTES) {
  const std::lock_guard lock(internal::state.mutex);
  return std::exchange(internal::state.writes[static_cast<size_t>(kind)], {});
}

}  // namespace twattila::kept_constants
