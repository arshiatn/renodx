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

#include <xmmintrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <utility>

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
// The loader's log for the one line below, set by the plugin's init before a window is written; nullptr: no line.
inline void (*loader_log)(const char* format, ...) noexcept = nullptr;
static std::atomic<bool> fallback_logged = false;

// [first, last) in ascending order of the key, equal keys in the order they came in. A list above CAP, or
// one whose buffer cannot be had, goes through its window's own two game functions, as the game's code called them.
// `window` is the list's call site as an index of the entry table. MUTANT other than 0 builds one wrong variant for
// the tests' own controls.
template <int MUTANT = 0>
static void SortByKey50(void** first, void** last, uint64_t depth, [[maybe_unused]] size_t window, uintptr_t loop_target,
                        uintptr_t final_target) noexcept {
  const auto count = static_cast<size_t>(last - first);
  if (count < 2) return;
  const auto key_of = [](const void* item) {
    uint64_t key = 0;
    if constexpr (MUTANT == 6) {
      std::memcpy(&key, static_cast<const std::byte*>(item) + 0x48, sizeof(key));
    } else {
      std::memcpy(&key, static_cast<const std::byte*>(item) + KEY_OFFSET, sizeof(key));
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
    if (in_order) return;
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
    return;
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
    return;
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
      return;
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
  if (in_order) return;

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
    return;
  }
  const SortPair* const sorted = scatter(pairs, pairs + count, [&ordering_bits_of_key](const SortPair& pair) {
    return ordering_bits_of_key(pair.key);
  });
  for (size_t index = 0; index < count; ++index) {
    first[index] = sorted[index].item;
  }
}

// A window's two game functions, from its own 16 game bytes: `call rel32` at its start and in its last 5 bytes.
struct WindowTargets {
  uintptr_t loop = 0;
  uintptr_t final_pass = 0;
};
inline constexpr size_t WINDOW_BYTES = 16;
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

// The windows, in SITES order: a window's place here is its index for SortByKey50.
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

// What a written window calls: rdi = first and rsi = last as the game set them for its own sort, rdx = the depth it
// computed for that sort's loop. One instantiation a window: each passes its own index and its own two functions.
template <SiteLabel WINDOW>
static void ATTILA64_GAME_CALL SortListEntry(void** first, void** last, uint64_t depth) noexcept {
  constexpr WindowTargets TARGETS = TargetsOf(SITES[WINDOW]);
  constexpr auto INDEX = static_cast<size_t>(std::ranges::find(WINDOW_LABELS, WINDOW) - WINDOW_LABELS.begin());
  SortByKey50(first, last, depth, INDEX, TARGETS.loop, TARGETS.final_pass);
}

struct Entry {
  SiteLabel label = LABEL_COUNT;
  ListSortFn function = nullptr;
};
static constexpr std::array<Entry, WINDOW_COUNT> ENTRIES = []<size_t... INDEX>(std::index_sequence<INDEX...>) {
  return std::array<Entry, WINDOW_COUNT>{
      {{.label = WINDOW_LABELS[INDEX], .function = &SortListEntry<WINDOW_LABELS[INDEX]>}...}};
}(std::make_index_sequence<WINDOW_COUNT>{});

}  // namespace twattila::attila64_plugin::list_sort
