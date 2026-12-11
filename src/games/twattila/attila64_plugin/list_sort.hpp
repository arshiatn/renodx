/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The base structure follows Sol Invictus, 64-bit Attila loader 1.3.28 `sort_fast.inc`, MIT,
// Copyright (c) 2026 Sol Invictus: (key, item) pairs, insertion up to 32 items, the in-order test, a per-thread
// buffer, byte digits with the constant-digit skip, and the game's own sort as the fallback. That file's notice:
//
// MIT License
//
// Copyright (c) 2026 Sol Invictus
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#pragma once

#include <windows.h>

#include <xmmintrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <shared_mutex>
#include <string>
#include <utility>

#include "battle_step.hpp"
#include "loader_api.h"
#include "sites.h"

// The game's draw lists of scenery (buildings and props, ground decals, cloth, campaign trees) are arrays of instance
// pointers that the game sorts by one unsigned 64-bit key per instance. SortByKey50 puts such a list in the same
// ascending order with a stable sort: equal keys keep the order they came in, so the result is the one every other
// stable sort gives. The textbook form is Knuth, TAOCP vol. 3, 5.2.5 (LSD radix sort with counting passes) and
// P. Terdiman, "Radix Sort Revisited" (2000: skipped passes, the already-sorted test).
// Ours beside that structure: the counting is a second pass over the pairs in cache and only over the bits that
// differ between keys, so the pass that reads the instances waits on one chain of loads only; two count tables
// against store-forward chains (the idea of zstd's parallel histogram, no code of it); 8-byte items of key bits and
// list index where both fit (key-indexed counting, Sedgewick and Wayne, Algorithms 4th ed., 5.1); and a prefetch of
// the keys ahead (Intel's and AMD's optimization guides: prefetch scheduling distance).
// A list's call site in the game (a SITE_SLOT_CALL row of sites.h, 16 bytes: the calls of the game's sort loop and of
// its final insertion pass) becomes a call of that site's entry here (ENTRIES; main.cpp writes the windows).
// The test arm SortCensus writes each window with its census entry instead (SortWithCensus): the game's own sort
// still orders the list, ours a copy, and the two are compared.
namespace twattila::attila64_plugin::list_sort {

// The two parts of the game's own sort of a list of pointers, as a list's call site calls them: the loop takes the
// depth limit the game computed from the list's length, the final insertion pass the range alone.
using ListSortFn = void(ATTILA64_GAME_CALL*)(void** first, void** last, uint64_t depth) noexcept;
using ListSortFinishFn = void(ATTILA64_GAME_CALL*)(void** first, void** last) noexcept;

inline constexpr size_t KEY_OFFSET = 0x50;
// Up to this many items: insertion on the stack.
inline constexpr size_t SMALL = 32;
// Above this many items the game's own sort runs: the bound of a thread's buffer (32 bytes an item, 8 MB, and the
// count tables). A power of two, as the buffer grows to one.
inline constexpr size_t CAP = 262144;
static_assert(std::has_single_bit(CAP), "a buffer grows to a power of two of items, never past the limit");
// How many items ahead the reading pass prefetches a key.
inline constexpr size_t PREFETCH_DISTANCE = 16;
inline constexpr uint32_t DIGIT_BITS = 8;
inline constexpr size_t COUNT_TABLES = 2;
inline constexpr size_t DIGIT_VALUES = size_t{1} << DIGIT_BITS;
inline constexpr size_t MOST_DIGITS = (64 + DIGIT_BITS - 1) / DIGIT_BITS;

struct SortPair {
  uint64_t key = 0;
  void* item = nullptr;
};
// One count per digit value, per digit, per table: at the buffer's start, so that a list of a few items, which
// needs none of it, does not pay for 16 KB of stack.
using DigitCounts = std::array<std::array<std::array<uint32_t, DIGIT_VALUES>, MOST_DIGITS>, COUNT_TABLES>;

// A sorting thread's work space, kept for its next list and never freed: the game's threads live as long as the
// process. A failed growth leaves it empty, so no later list can take the freed buffer for one that fits.
struct Scratch {
  std::byte* buffer = nullptr;  // the count tables, then the items
  uint32_t capacity = 0;        // in items, at 2 * sizeof(SortPair) bytes each
};
static thread_local Scratch scratch;

// Where the buffer's memory comes from. The plugin never changes it; a test sets a function that fails on demand.
inline std::byte* (*allocate)(size_t bytes) noexcept = [](size_t bytes) noexcept {
  return new (std::nothrow) std::byte[bytes];
};
// The loader's log for the lines below, set by the plugin's init before a window is written; nullptr: no line.
inline void (*loader_log)(const char* format, ...) noexcept = nullptr;
static std::atomic<bool> fallback_logged = false;

// An instance's sort key.
[[nodiscard]] inline uint64_t KeyOf(const void* item) noexcept {
  uint64_t key = 0;
  std::memcpy(&key, static_cast<const std::byte*>(item) + KEY_OFFSET, sizeof(key));
  return key;
}

// The way a list went through SortByKey50, for the census's counts: in order as it came (a list of fewer than two
// items too), insertion on the stack, the game's own sort, or the radix passes over packed words or over pairs.
enum SortPath : uint8_t { PATH_IN_ORDER, PATH_SMALL, PATH_GAME, PATH_PACKED, PATH_PAIRS, PATH_COUNT };

// [first, last) in ascending order of the key, equal keys in the order they came in. A list above CAP, or
// one whose buffer cannot be had, goes through its window's own two game functions, as the game's code called them.
// Returns the way the list went. MUTANT other than 0 builds one wrong variant for
// the tests' own controls.
template <int MUTANT = 0>
static SortPath SortByKey50(void** first, void** last, uint64_t depth, uintptr_t loop_target,
                            uintptr_t final_target) noexcept {
  const auto count = static_cast<size_t>(last - first);
  if (count < 2) return PATH_IN_ORDER;
  const auto key_of = [](const void* item) {
    uint64_t key = 0;
    if constexpr (MUTANT == 6) {
      std::memcpy(&key, static_cast<const std::byte*>(item) + 0x48, sizeof(key));
    } else {
      key = KeyOf(item);
    }
    if constexpr (MUTANT == 5) {
      key = ~key;
    }
    if constexpr (MUTANT == 12) {
      key ^= uint64_t{1} << 63;
    }
    return key;
  };
  const auto breaks_order = [](uint64_t key, uint64_t key_before) {
    if constexpr (MUTANT == 7) {
      return key > key_before;
    } else {
      return key < key_before;
    }
  };
  // What the first key is compared with: no key breaks the order against it.
  constexpr uint64_t BEFORE_FIRST_KEY = ((MUTANT == 7) ? ~uint64_t{0} : 0);

  if (count <= SMALL) {
    std::array<SortPair, SMALL> pairs;
    bool in_order = true;
    uint64_t key_before = BEFORE_FIRST_KEY;
    // All keys first: these loads do not wait for each other.
    for (size_t index = 0; index < count; ++index) {
      const uint64_t key = key_of(first[index]);
      pairs[index] = {.key = key, .item = first[index]};
      if (breaks_order(key, key_before)) {
        in_order = false;
      }
      key_before = key;
    }
    if (in_order) return PATH_IN_ORDER;
    for (size_t index = 1; index < count; ++index) {
      const SortPair moved = pairs[index];
      size_t place = index;
      // A pair moves up only past a larger key, so equal keys keep their order.
      while (place > 0) {
        if constexpr (MUTANT == 1) {
          if (pairs[place - 1].key < moved.key) break;
        } else {
          if (pairs[place - 1].key <= moved.key) break;
        }
        pairs[place] = pairs[place - 1];
        --place;
      }
      pairs[place] = moved;
    }
    for (size_t index = 0; index < count; ++index) {
      first[index] = pairs[index].item;
    }
    return PATH_SMALL;
  }

  // rdx at the call site is the depth the game computed for its loop: passed on unchanged.
  const auto game_sort = [&]() {
    if (loader_log != nullptr && !fallback_logged.exchange(true)) {
      loader_log(
          "renodx_attila64: scenery sort: a list of %zu items went to the game's sort (over the limit or no "
          "memory), first time only",
          count);
    }
    reinterpret_cast<ListSortFn>(loop_target)(first, last, depth);
    reinterpret_cast<ListSortFinishFn>(final_target)(first, last);
  };
  if (count > CAP) {
    game_sort();
    return PATH_GAME;
  }
  if (scratch.capacity < count) {
    // Nothing is copied: the old buffer goes first, and the space is empty until the new one is there.
    delete[] scratch.buffer;
    scratch.buffer = nullptr;
    if constexpr (MUTANT != 16) {
      scratch.capacity = 0;
    }
    // A power of two, so a list that grows a little each frame does not allocate each frame.
    const size_t capacity = std::bit_ceil(count);
    scratch.buffer = allocate(sizeof(DigitCounts) + (capacity * 2 * sizeof(SortPair)));
    if (scratch.buffer == nullptr) {
      if constexpr (MUTANT != 10) {
        game_sort();
      }
      return PATH_GAME;
    }
    if constexpr (MUTANT != 14) {
      scratch.capacity = static_cast<uint32_t>(capacity);
    }
  }

  // The reading pass: the keys beside their items, which bits any key has and which all have, and whether the list
  // is in order already. No counting here: each count would add a second chain of dependent loads and stores.
  auto* const pairs = reinterpret_cast<SortPair*>(scratch.buffer + sizeof(DigitCounts));
  uint64_t any_key_bits = 0;
  uint64_t all_key_bits = ~uint64_t{0};
  uint64_t key_before = BEFORE_FIRST_KEY;
  bool in_order = true;
  for (size_t index = 0; index < count; ++index) {
    if (index + PREFETCH_DISTANCE < count) {
      _mm_prefetch(static_cast<const char*>(first[index + PREFETCH_DISTANCE]) + KEY_OFFSET,
                   _MM_HINT_T0);
    }
    const uint64_t key = key_of(first[index]);
    pairs[index] = {.key = key, .item = first[index]};
    any_key_bits |= key;
    all_key_bits &= key;
    if (breaks_order(key, key_before)) {
      in_order = false;
    }
    key_before = key;
  }
  if (in_order) return PATH_IN_ORDER;

  // Only the bits that differ between keys can order them: [lowest, lowest + span). A list out of order has one.
  uint64_t varying_bits = any_key_bits ^ all_key_bits;
  if constexpr (MUTANT == 2) {
    varying_bits = (any_key_bits ^ pairs[0].key) | 1;
  }
  const auto lowest = static_cast<uint32_t>(std::countr_zero(varying_bits));
  const uint32_t span = static_cast<uint32_t>(std::bit_width(varying_bits)) - lowest;
  constexpr uint64_t DIGIT_MASK = DIGIT_VALUES - 1;
  const size_t digits = (span + DIGIT_BITS - 1) / DIGIT_BITS;
  // A key's varying bits from bit 0 and nothing else: the counts, the packed items and the pairs' passes must read
  // the same digits, and the last digit may reach past the span into bits that all keys share.
  const auto ordering_bits_of_key = [lowest, span_mask = ~uint64_t{0} >> (64 - span)](uint64_t key) {
    return (key >> lowest) & span_mask;
  };

  // The counting pass, over the pairs in cache: one count per digit of the varying bits. Even and odd items count
  // into tables of their own, so two items with the same digit in a row do not wait on one count's store.
  auto& counts = *reinterpret_cast<DigitCounts*>(scratch.buffer);
  for (auto& table : counts) {
    std::memset(table.data(), 0, digits * sizeof(table[0]));
  }
  for (size_t index = 0; index < count; ++index) {
    uint64_t ordering_bits = ordering_bits_of_key(pairs[index].key);
    if constexpr (MUTANT == 24) {
      ordering_bits = pairs[index].key >> lowest;
    }
    auto& table = counts[index % COUNT_TABLES];
    for (size_t digit = 0; digit < digits; ++digit) {
      ++table[digit][(ordering_bits >> (digit * DIGIT_BITS)) & DIGIT_MASK];
    }
  }
  auto& digit_counts = counts[0];
  if constexpr (MUTANT != 4) {
    for (size_t table = 1; table < COUNT_TABLES; ++table) {
      for (size_t digit = 0; digit < digits; ++digit) {
        for (size_t value = 0; value < DIGIT_VALUES; ++value) {
          digit_counts[digit][value] += counts[table][digit][value];
        }
      }
    }
  }

  // The scatter passes from the lowest digit up, each stable (a digit's places counted up from its first, the items
  // taken first to last), between `from` and `to` in turn; a digit that is the same in every key moves nothing and
  // is skipped. `ordering_bits_of` gives an element's varying key bits from bit 0. Returns where the sorted
  // elements are.
  const auto scatter = [&](auto* from, auto* to, const auto& ordering_bits_of) {
    for (size_t digit = 0; digit < digits; ++digit) {
      auto& places = digit_counts[digit];
      const uint32_t shift = static_cast<uint32_t>(digit) * DIGIT_BITS;
      if (places[(ordering_bits_of(from[0]) >> shift) & DIGIT_MASK] == count) {
        if constexpr (MUTANT == 23) {
          std::swap(from, to);
        }
        continue;
      }
      uint32_t before = 0;
      for (uint32_t& place : places) {
        const uint32_t with_value = place;
        if constexpr (MUTANT == 11) {
          place = before + with_value;
        } else {
          place = before;
        }
        before += with_value;
      }
      for (size_t index = 0; index < count; ++index) {
        uint32_t& place = places[(ordering_bits_of(from[index]) >> shift) & DIGIT_MASK];
        if constexpr (MUTANT == 11) {
          to[--place] = from[index];
        } else {
          to[place++] = from[index];
        }
      }
      std::swap(from, to);
    }
    return from;
  };

  // Packed: where the varying key bits and the list index fit one 64-bit word, the passes move 8 bytes an item in
  // place of 16. The index is the item's place in the list as it came, below the key bits and never a digit, so
  // equal keys keep their order by construction; it finds the item in the pairs afterwards.
  uint32_t index_bits = static_cast<uint32_t>(std::bit_width(count - 1));
  if (span + index_bits <= 64) {
    if constexpr (MUTANT == 3) {
      --index_bits;
    }
    auto* const words = reinterpret_cast<uint64_t*>(pairs + count);
    for (size_t index = 0; index < count; ++index) {
      words[index] = (ordering_bits_of_key(pairs[index].key) << index_bits) | index;
    }
    const uint64_t* const sorted = scatter(words, words + count, [index_bits](uint64_t word) {
      return word >> index_bits;
    });
    const uint64_t index_mask = (uint64_t{1} << index_bits) - 1;
    for (size_t index = 0; index < count; ++index) {
      first[index] = pairs[sorted[index] & index_mask].item;
    }
    return PATH_PACKED;
  }
  const SortPair* const sorted = scatter(pairs, pairs + count, [&ordering_bits_of_key](const SortPair& pair) {
    return ordering_bits_of_key(pair.key);
  });
  for (size_t index = 0; index < count; ++index) {
    first[index] = sorted[index].item;
  }
  return PATH_PAIRS;
}

// A window's two game functions, from its own 16 game bytes: `call rel32` at its start and in its last 5 bytes.
struct WindowTargets {
  uintptr_t loop = 0;
  uintptr_t final_pass = 0;
};
inline constexpr size_t WINDOW_BYTES = SITE_MAX_LENGTH;
inline constexpr size_t WINDOW_CALL_BYTES = 5;
[[nodiscard]] constexpr WindowTargets TargetsOf(const Site& window) {
  const auto call_target = [&window](size_t call_offset) {
    uint32_t displacement = 0;
    for (size_t byte = 0; byte < sizeof(displacement); ++byte) {
      displacement |= uint32_t{window.window[SITE_MARGIN + call_offset + 1 + byte]} << (8 * byte);
    }
    return uintptr_t{window.address} + call_offset + WINDOW_CALL_BYTES + static_cast<int32_t>(displacement);
  };
  return {.loop = call_target(0), .final_pass = call_target(WINDOW_BYTES - WINDOW_CALL_BYTES)};
}

// The windows, in SITES order.
inline constexpr auto WINDOW_COUNT = static_cast<size_t>(std::ranges::count(SITES, SITE_SLOT_CALL, &Site::kind));
inline constexpr std::array<SiteLabel, WINDOW_COUNT> WINDOW_LABELS = [] {
  std::array<SiteLabel, WINDOW_COUNT> labels = {};
  size_t window = 0;
  for (const Site& site : SITES) {
    if (site.kind != SITE_SLOT_CALL) continue;
    labels[window] = static_cast<SiteLabel>(site.label);
    ++window;
  }
  return labels;
}();
static_assert(std::ranges::all_of(WINDOW_LABELS, [](SiteLabel label) {
                const Site& window = SITES[label];
                return window.length == WINDOW_BYTES && window.window[SITE_MARGIN] == 0xe8
                       && window.window[SITE_MARGIN + WINDOW_BYTES - WINDOW_CALL_BYTES] == 0xe8;
              }),
              "a list sort window is 16 bytes that start and end with a call rel32");

// The test arm SortCensus (plugin_block.h INI_SORT_CENSUS): what the census counts, per window in WINDOW_LABELS'
// order. D_key: the lists whose keys stand in another order after our sort than after the window's own (one of the
// two is no sort by the key). D_tie: the lists whose keys agree while other items stand in their places (equal keys
// in another order, which two stable sorts never give). original_order: whether the window's own sort kept the
// equal keys of the census's own list in order (SortWithCensus), which says what its D_tie may be.
// Isolated counts, each read alone by one bar of the test: atomics, and a line may read its counts a few lists apart.
enum OriginalOrder : uint8_t { ORIGINAL_NOT_RUN, ORIGINAL_RUNNING, ORIGINAL_STABLE, ORIGINAL_NOT_STABLE };
struct WindowCensus {
  std::atomic<uint64_t> lists = 0;
  std::atomic<uint64_t> lists_with_ties = 0;
  std::atomic<uint64_t> key_differences = 0;
  std::atomic<uint64_t> tie_differences = 0;
  std::atomic<OriginalOrder> original_order = ORIGINAL_NOT_RUN;
};
// The census's one-frame file: every list of two or more items whose sort starts within TRACE_SPAN (about one frame
// of a full battle) of the TRACE_AFTER_RADIX_LISTS-th list the radix passes sorted, as it came: the window's address
// and the item count (uint32_t each), then per item its key and its pointer less the list's lowest pointer (uint64_t
// each), behind TRACE_MAGIC. The bench's cells rebuild the lists and their layout from it. The first list that
// starts after the span writes the file.
enum TracePhase : uint8_t { TRACE_WAITING, TRACE_RECORDING, TRACE_DONE };
inline constexpr uint64_t TRACE_AFTER_RADIX_LISTS = 5000;
inline constexpr std::chrono::milliseconds TRACE_SPAN{50};
inline constexpr size_t TRACE_FILE_LIMIT = 4'000'000;
inline constexpr std::array<char, 8> TRACE_MAGIC = {'R', 'D', 'X', 'S', 'O', 'R', 'T', '1'};
struct FrameRecord {
  std::unique_ptr<std::byte[]> bytes;  // TRACE_FILE_LIMIT of them while recording
  size_t size = 0;
  size_t lists = 0;
  size_t items = 0;
  size_t lists_left_out = 0;  // those that no longer fit
};
struct FrameTrace {
  std::shared_mutex mutex;
  TracePhase phase = TRACE_WAITING;
  std::chrono::steady_clock::time_point end;
  FrameRecord record;
};
struct Census {
  std::array<WindowCensus, WINDOW_COUNT> windows;
  std::array<std::atomic<uint64_t>, PATH_COUNT> paths = {};
  std::atomic<uint64_t> lists = 0;
  std::atomic<uint64_t> radix_lists = 0;
  std::atomic<size_t> largest_list = 0;
  FrameTrace trace;
  // Where the one-frame file goes, set by the plugin's init before a window is written.
  std::wstring trace_path;
};
static Census census;
// The census's line comes when the lists of all windows reach these counts: the loader tells a plugin of no exit.
inline constexpr std::array<uint64_t, 2> CENSUS_LINE_LISTS = {10'000, 100'000};
// The census's own list at a window's first call: equal keys in every stretch, so a sort that does not keep them in
// order shows. Its instances are the size of the game's smallest (the key's place is all the sorts read) and lie in
// the order of the list as it goes in.
inline constexpr size_t TIE_LIST_ITEMS = 5000;
inline constexpr size_t TIE_LIST_INSTANCE_BYTES = 0x60;

// A census entry's body: [first, last) through the window's own two game functions, exactly as the game's code
// called them, so the frame is the one a start without us draws; a copy of the list through SortByKey50; both
// results into the counts of `window` (its number in WINDOW_LABELS). A list whose copy cannot be had is sorted by
// the game's functions and not counted.
static void SortWithCensus(void** first, void** last, uint64_t depth, size_t window, uintptr_t loop_target,
                           uintptr_t final_target) noexcept {
  WindowCensus& counts = census.windows[window];
  const auto game_sort = [loop_target, final_target](void** list, void** list_end, uint64_t list_depth) {
    reinterpret_cast<ListSortFn>(loop_target)(list, list_end, list_depth);
    reinterpret_cast<ListSortFinishFn>(final_target)(list, list_end);
  };
  // `ours` against `original`, two results from one list of `count` items, into the window's two difference counts.
  // Returns whether the list holds equal keys (read from ours: in key order they stand side by side).
  const auto count_differences = [&counts](void* const* original, void* const* ours, size_t count) {
    bool same_items = true;
    bool same_keys = true;
    bool ties = false;
    uint64_t key_before = 0;
    for (size_t index = 0; index < count; ++index) {
      const uint64_t key = KeyOf(ours[index]);
      same_items = same_items && original[index] == ours[index];
      same_keys = same_keys && KeyOf(original[index]) == key;
      ties = ties || (index != 0 && key == key_before);
      key_before = key;
    }
    if (!same_keys) {
      ++counts.key_differences;
    } else if (!same_items) {
      ++counts.tie_differences;
    }
    return ties;
  };

  if (OriginalOrder not_run = ORIGINAL_NOT_RUN;
      counts.original_order.compare_exchange_strong(not_run, ORIGINAL_RUNNING)) {
    constexpr std::array<uint64_t, 3> TIE_KEYS = {0x4000000000000300, 0x0000000100000000, 0x2000080000000001};
    const std::unique_ptr<std::byte[]> instances(
        new (std::nothrow) std::byte[TIE_LIST_ITEMS * TIE_LIST_INSTANCE_BYTES]());
    const std::unique_ptr<void*[]> lists(new (std::nothrow) void*[2 * TIE_LIST_ITEMS]);
    OriginalOrder order = ORIGINAL_NOT_RUN;
    if (instances != nullptr && lists != nullptr) {
      void** const by_original = lists.get();
      void** const by_ours = by_original + TIE_LIST_ITEMS;
      for (size_t index = 0; index < TIE_LIST_ITEMS; ++index) {
        std::byte* const instance = instances.get() + (index * TIE_LIST_INSTANCE_BYTES);
        // The keys in no pattern a sort could follow: Knuth's multiplicative hash of the index (TAOCP vol. 3, 6.4).
        const uint64_t key = TIE_KEYS[((static_cast<uint32_t>(index) * 2654435761U) >> 16) % TIE_KEYS.size()];
        std::memcpy(instance + KEY_OFFSET, &key, sizeof(key));
        by_original[index] = instance;
        by_ours[index] = instance;
      }
      // The depth the game's prepares hand the loop: twice the count's top bit (main.cpp's game-start probes).
      constexpr uint64_t TIE_LIST_DEPTH = 2 * (static_cast<uint64_t>(std::bit_width(TIE_LIST_ITEMS)) - 1);
      game_sort(by_original, by_original + TIE_LIST_ITEMS, TIE_LIST_DEPTH);
      SortByKey50(by_ours, by_ours + TIE_LIST_ITEMS, TIE_LIST_DEPTH, loop_target, final_target);
      count_differences(by_original, by_ours, TIE_LIST_ITEMS);
      // The one result a stable sort gives: ascending keys, and equal keys in the order they went in, which is the
      // order of their instances' addresses. (No std::stable_sort for a reference: its code is not the same in
      // the DLL's two builds, which build.ps1 compares.)
      const bool stable = std::adjacent_find(by_original, by_original + TIE_LIST_ITEMS,
                                             [](const void* before, const void* item) {
                                               return KeyOf(before) > KeyOf(item)
                                                      || (KeyOf(before) == KeyOf(item) && before > item);
                                             })
                          == by_original + TIE_LIST_ITEMS;
      order = (stable ? ORIGINAL_STABLE : ORIGINAL_NOT_STABLE);
    }
    counts.original_order.store(order);
  }

  const auto count = static_cast<size_t>(last - first);
  const std::unique_ptr<void*[]> copy(new (std::nothrow) void*[count]);
  if (copy == nullptr) {
    game_sort(first, last, depth);
    return;
  }
  std::copy(first, last, copy.get());

  // The one-frame file's record takes the list as it came; the list that ends the span takes the record with it.
  FrameRecord finished;
  {
    const std::scoped_lock lock(census.trace.mutex);
    if (census.trace.phase == TRACE_RECORDING) {
      FrameRecord& record = census.trace.record;
      const size_t list_bytes = (2 * sizeof(uint32_t)) + (count * 2 * sizeof(uint64_t));
      if (std::chrono::steady_clock::now() >= census.trace.end) {
        census.trace.phase = TRACE_DONE;
        finished = std::move(record);
      } else if (count >= 2 && (record.lists_left_out != 0 || record.size + list_bytes > TRACE_FILE_LIMIT)) {
        // From the first list that no longer fits on none goes in: the file is the frame's start, whole.
        ++record.lists_left_out;
      } else if (count >= 2) {
        const std::array<uint32_t, 2> head = {SITES[WINDOW_LABELS[window]].address, static_cast<uint32_t>(count)};
        std::memcpy(record.bytes.get() + record.size, head.data(), sizeof(head));
        record.size += sizeof(head);
        const auto lowest = reinterpret_cast<uintptr_t>(*std::min_element(first, last));
        for (size_t index = 0; index < count; ++index) {
          const std::array<uint64_t, 2> item = {KeyOf(first[index]), reinterpret_cast<uintptr_t>(first[index]) - lowest};
          std::memcpy(record.bytes.get() + record.size, item.data(), sizeof(item));
          record.size += sizeof(item);
        }
        ++record.lists;
        record.items += count;
      }
    }
  }
  if (finished.bytes != nullptr) {
    std::FILE* file = nullptr;
    const bool written = _wfopen_s(&file, census.trace_path.c_str(), L"wb") == 0
                         && std::fwrite(finished.bytes.get(), 1, finished.size, file) == finished.size;
    if (file != nullptr) {
      std::fclose(file);
    }
    if (loader_log != nullptr && written) {
      loader_log("renodx_attila64: scenery sort census: one frame of %zu lists (%zu items, %zu bytes, %zu lists left "
                 "out) to %ls",
                 finished.lists, finished.items, finished.size, finished.lists_left_out, census.trace_path.c_str());
    } else if (loader_log != nullptr) {
      loader_log("renodx_attila64: scenery sort census: the one-frame file %ls could not be written",
                 census.trace_path.c_str());
    }
  }

  game_sort(first, last, depth);
  const SortPath path = SortByKey50(copy.get(), copy.get() + count, depth, loop_target, final_target);
  if (count_differences(first, copy.get(), count)) {
    ++counts.lists_with_ties;
  }
  ++counts.lists;
  ++census.paths[path];
  size_t largest = census.largest_list.load();
  while (largest < count) {
    if (census.largest_list.compare_exchange_weak(largest, count)) break;
  }
  if ((path == PATH_PACKED || path == PATH_PAIRS) && census.radix_lists.fetch_add(1) + 1 == TRACE_AFTER_RADIX_LISTS) {
    std::unique_ptr<std::byte[]> bytes(new (std::nothrow) std::byte[TRACE_FILE_LIMIT]);
    if (bytes != nullptr) {
      std::memcpy(bytes.get(), TRACE_MAGIC.data(), TRACE_MAGIC.size());
      const std::scoped_lock lock(census.trace.mutex);
      census.trace.record = {.bytes = std::move(bytes), .size = TRACE_MAGIC.size()};
      census.trace.end = std::chrono::steady_clock::now() + TRACE_SPAN;
      census.trace.phase = TRACE_RECORDING;
    } else if (loader_log != nullptr) {
      loader_log("renodx_attila64: scenery sort census: no memory for the one-frame file, none written");
    }
  }
  if (const uint64_t lists = census.lists.fetch_add(1) + 1;
      loader_log != nullptr && std::ranges::find(CENSUS_LINE_LISTS, lists) != CENSUS_LINE_LISTS.end()) {
    constexpr std::array<const char*, 4> ORDER_WORDS = {"n/a", "n/a", "yes", "no"};
    std::array<char, 2048> line = {};
    size_t length = 0;
    // snprintf's count of a text that did not fit is past the buffer: the next piece then starts at its end.
    const auto written = [&line, &length](int characters) {
      length = std::min(length + static_cast<size_t>(std::max(characters, 0)), line.size() - 1);
    };
    written(std::snprintf(line.data(), line.size(), "renodx_attila64: scenery sort census at %llu lists: ",
                          static_cast<unsigned long long>(lists)));
    for (size_t index = 0; index < WINDOW_COUNT; ++index) {
      const WindowCensus& of_window = census.windows[index];
      written(std::snprintf(
          line.data() + length, line.size() - length,
          "%#x %llu lists, %llu with ties, %llu D_key, %llu D_tie, orig stable %s%s",
          SITES[WINDOW_LABELS[index]].address, static_cast<unsigned long long>(of_window.lists.load()),
          static_cast<unsigned long long>(of_window.lists_with_ties.load()),
          static_cast<unsigned long long>(of_window.key_differences.load()),
          static_cast<unsigned long long>(of_window.tie_differences.load()),
          ORDER_WORDS[of_window.original_order.load()], ((index + 1 < WINDOW_COUNT) ? "; " : "")));
    }
    written(std::snprintf(line.data() + length, line.size() - length,
                          " | n<=32 %llu, in-order %llu, radix %llu, packed %llu, pair %llu, largest n %zu",
                          static_cast<unsigned long long>(census.paths[PATH_SMALL].load()),
                          static_cast<unsigned long long>(census.paths[PATH_IN_ORDER].load()),
                          static_cast<unsigned long long>(census.radix_lists.load()),
                          static_cast<unsigned long long>(census.paths[PATH_PACKED].load()),
                          static_cast<unsigned long long>(census.paths[PATH_PAIRS].load()),
                          census.largest_list.load()));
    loader_log("%s", line.data());
  }
}

// What a written window calls: rdi = first and rsi = last as the game set them for its own sort, rdx = the depth it
// computed for that sort's loop. One instantiation a window: each passes its own two functions. (Windows that
// call the same two are the same code, which a linker may fold into one address.)
template <SiteLabel WINDOW>
static void ATTILA64_GAME_CALL SortListEntry(void** first, void** last, uint64_t depth) noexcept {
  constexpr WindowTargets TARGETS = TargetsOf(SITES[WINDOW]);
  SortByKey50(first, last, depth, TARGETS.loop, TARGETS.final_pass);
}
// What a window calls on a census start: the same arguments, and the window's own number for its counts. MUTANT 20
// counts every window as the first, for the tests' own control.
template <SiteLabel WINDOW, int MUTANT = 0>
static void ATTILA64_GAME_CALL CensusListEntry(void** first, void** last, uint64_t depth) noexcept {
  constexpr WindowTargets TARGETS = TargetsOf(SITES[WINDOW]);
  constexpr auto WINDOW_NUMBER = ((MUTANT == 20) ? size_t{0}
                                                 : static_cast<size_t>(std::ranges::find(WINDOW_LABELS, WINDOW)
                                                                       - WINDOW_LABELS.begin()));
  SortWithCensus(first, last, depth, WINDOW_NUMBER, TARGETS.loop, TARGETS.final_pass);
}

struct Entry {
  SiteLabel label = LABEL_COUNT;
  ListSortFn function = nullptr;
  ListSortFn census_function = nullptr;
};
static constexpr std::array<Entry, WINDOW_COUNT> ENTRIES = []<size_t... INDEX>(std::index_sequence<INDEX...>) {
  return std::array<Entry, WINDOW_COUNT>{{{.label = WINDOW_LABELS[INDEX],
                                           .function = &SortListEntry<WINDOW_LABELS[INDEX]>,
                                           .census_function = &CensusListEntry<WINDOW_LABELS[INDEX]>}...}};
}(std::make_index_sequence<WINDOW_COUNT>{});

// Whether another party's sort stands in `window`, a list sort window whose 16 bytes CheckSite found not to be the
// game's. PerfFix 7.7.1 sorts three of these lists himself and writes his call into their windows (on a real start
// those three windows differed, while the game functions they called held the game's bytes). Read only, and
// decided by shape, with no byte of anyone's code in this file: the bytes around the window are the game's, and the
// window's first instruction leaves the game (its second call, when the first still calls the game's loop): a call
// or jmp rel32, a call or jmp through an address that lies in the window itself (the form this plugin writes too),
// or an address loaded into a register (mov r64, imm64) that the next instruction calls or jumps through.
// Another party's it is when that destination is committed executable memory outside every module or in the image
// of a loaded module named perffix64.dll, the one party known to sort these lists. Then the plugin stands aside
// (main.cpp: the window's group is in, nothing is written there, the list keeps that party's sort). Anything else
// stays unknown code and the window's refusal stands, with a second line of the 16 bytes found. The first line says
// what was read either way (the window's hash with its margins, the shape, the destination and whose memory that
// is): a start under another version is its own record.
[[nodiscard]] inline bool OtherSortAt(const LoaderApi& api, const Site& window) {
  const auto* live = reinterpret_cast<const uint8_t*>(uintptr_t{window.address});
  const bool around_is_games =
      std::memcmp(live - SITE_MARGIN, window.window.data(), SITE_MARGIN) == 0
      && std::memcmp(live + window.length, window.window.data() + SITE_MARGIN + window.length, SITE_MARGIN) == 0;
  const auto rel32_target = [live, &window](size_t at) {
    int32_t displacement = 0;
    std::memcpy(&displacement, live + at + 1, sizeof(displacement));
    return uintptr_t{window.address} + at + WINDOW_CALL_BYTES + displacement;
  };
  constexpr size_t SECOND_CALL = WINDOW_BYTES - WINDOW_CALL_BYTES;
  constexpr size_t THROUGH_BYTES = 6;  // call or jmp qword [rip + disp32]
  constexpr size_t LOAD_BYTES = 10;    // mov r64, imm64
  const char* shape = "no branch read";
  uintptr_t target = 0;
  if (!around_is_games) {
    shape = "the bytes around it are not the game's either, no branch read";
  } else if (live[0] == 0xe8 && rel32_target(0) == TargetsOf(window).loop && live[SECOND_CALL] == 0xe8) {
    shape = "its second call goes";
    target = rel32_target(SECOND_CALL);
  } else if (live[0] == 0xe8 || live[0] == 0xe9) {
    shape = "its first instruction goes";
    target = rel32_target(0);
  } else if (live[0] == 0xff && (live[1] == 0x15 || live[1] == 0x25)) {
    int32_t displacement = 0;
    std::memcpy(&displacement, live + 2, sizeof(displacement));
    if (displacement >= 0 && THROUGH_BYTES + displacement + sizeof(target) <= WINDOW_BYTES) {
      shape = "its first instruction goes through its own address";
      std::memcpy(&target, live + THROUGH_BYTES + displacement, sizeof(target));
    }
  } else if ((live[0] == 0x48 || live[0] == 0x49) && (live[1] & 0xf8) == 0xb8) {
    // REX.W (with REX.B for r8-r15) B8+r imm64, then [41] FF /2 (call) or /4 (jmp) with the same register.
    const uint8_t* next = live + LOAD_BYTES;
    const bool high_register = live[0] == 0x49;
    if (!high_register || next[0] == 0x41) {
      next += (high_register ? 1 : 0);
      const uint8_t register_number = live[1] & 0x07;
      if (next[0] == 0xff && (next[1] == (0xd0 | register_number) || next[1] == (0xe0 | register_number))) {
        shape = "its first instruction loads the address its second goes";
        std::memcpy(&target, live + 2, sizeof(target));
      }
    }
  }
  constexpr DWORD EXECUTABLE = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
  const HMODULE perffix = GetModuleHandleW(L"perffix64.dll");
  MEMORY_BASIC_INFORMATION region = {};
  char owner[64] = "no memory";
  bool other_sort = false;
  if (target == 0) {
    std::snprintf(owner, sizeof(owner), "nothing");
  } else if (target >= api.game_lo && target < api.game_hi) {
    std::snprintf(owner, sizeof(owner), "the game");
  } else if (VirtualQuery(reinterpret_cast<const void*>(target), &region, sizeof(region)) != 0
             && region.State == MEM_COMMIT) {
    const bool code = (region.Protect & EXECUTABLE) != 0 && (region.Protect & PAGE_GUARD) == 0;
    char path[MAX_PATH] = {};
    if (region.Type == MEM_IMAGE
        && GetModuleFileNameA(static_cast<HMODULE>(region.AllocationBase), path, sizeof(path)) != 0) {
      const char* name = std::strrchr(path, '\\');
      std::snprintf(owner, sizeof(owner), "%s", ((name != nullptr) ? (name + 1) : path));
      other_sort = code && perffix != nullptr && region.AllocationBase == perffix;
    } else {
      std::snprintf(owner, sizeof(owner), "%s", (code ? "code outside every module" : "memory that is no code"));
      other_sort = code && perffix != nullptr && region.Type != MEM_IMAGE;
    }
  }
  api.log("renodx_attila64: scenery sort: window %#x is not the game's (window %016llx): %s to %#zx in %s, perffix64 "
          "%s: %s",
          window.address,
          battle_step::Fnv1a<uint64_t>(live - SITE_MARGIN, (2 * SITE_MARGIN) + window.length), shape, target, owner,
          ((perffix != nullptr) ? "loaded" : "not loaded"), (other_sort ? "another party's sort" : "unknown code"));
  if (!other_sort) {
    char found[(3 * WINDOW_BYTES) + 1] = {};
    for (size_t byte = 0; byte < WINDOW_BYTES; ++byte) {
      std::snprintf(found + (3 * byte), sizeof(found) - (3 * byte), "%02x ", live[byte]);
    }
    found[(3 * WINDOW_BYTES) - 1] = '\0';
    api.log("renodx_attila64: scenery sort: window %#x holds %s", window.address, found);
  }
  return other_sort;
}

}  // namespace twattila::attila64_plugin::list_sort
