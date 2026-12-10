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

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <utility>

#include "loader_api.h"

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
namespace twattila::attila64_plugin {

// The two parts of the game's own sort of such a list, as a list's call site calls them: the loop takes the depth
// limit the game computed from the list's length, the final insertion pass the range alone.
using SortListFn = void(ATTILA64_GAME_CALL*)(void** first, void** last, uint64_t depth) noexcept;
using FinishListSortFn = void(ATTILA64_GAME_CALL*)(void** first, void** last) noexcept;

inline constexpr size_t LIST_SORT_KEY_OFFSET = 0x50;
// Up to this many items: insertion on the stack.
inline constexpr size_t LIST_SORT_SMALL = 32;
// Above this many items the game's own sort runs: the bound of a thread's buffer (32 bytes an item, 8 MB).
inline constexpr size_t LIST_SORT_CAP = 262144;
// How many items ahead the reading pass prefetches a key.
inline constexpr size_t LIST_SORT_PREFETCH_DISTANCE = 16;
inline constexpr uint32_t LIST_SORT_DIGIT_BITS = 8;
inline constexpr size_t LIST_SORT_COUNT_TABLES = 2;

struct SortPair {
  uint64_t key = 0;
  void* item = nullptr;
};

// A sorting thread's work space, kept for its next list and never freed: the game's threads live as long as the
// process. A failed growth leaves it empty, so no later list can take the freed buffer for one that fits.
struct SortScratch {
  std::byte* buffer = nullptr;
  uint32_t capacity = 0;  // in items, at 2 * sizeof(SortPair) bytes each
};
static thread_local SortScratch sort_scratch;

// Where the buffer's memory comes from. The plugin never changes it; a test sets a function that fails on demand.
inline std::byte* (*list_sort_allocate)(size_t bytes) noexcept = [](size_t bytes) noexcept {
  return new (std::nothrow) std::byte[bytes];
};
// The loader's log for the one line below, set by the plugin's init before a list can come here; nullptr: no line.
inline void (*list_sort_log)(const char* format, ...) noexcept = nullptr;
static std::atomic<bool> list_sort_fallback_logged = false;

// [first, last) in ascending order of the key, equal keys in the order they came in. A list above LIST_SORT_CAP, or
// one whose buffer cannot be had, goes through its window's own two game functions, as the game's code called them.
// `window` is the list's call site as an index of the entry table. MUTANT other than 0 builds one wrong variant for
// the tests' own controls.
template <int MUTANT = 0>
void SortByKey50(void** first, void** last, uint64_t depth, [[maybe_unused]] size_t window, uintptr_t loop_target,
                 uintptr_t final_target) noexcept {
  const auto count = static_cast<size_t>(last - first);
  if (count < 2) return;
  const auto key_of = [](const void* item) {
    uint64_t key = 0;
    if constexpr (MUTANT == 6) {
      std::memcpy(&key, static_cast<const std::byte*>(item) + 0x48, sizeof(key));
    } else {
      std::memcpy(&key, static_cast<const std::byte*>(item) + LIST_SORT_KEY_OFFSET, sizeof(key));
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

  if (count <= LIST_SORT_SMALL) {
    std::array<SortPair, LIST_SORT_SMALL> pairs;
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
    if (list_sort_log != nullptr && !list_sort_fallback_logged.exchange(true)) {
      list_sort_log(
          "renodx_attila64: scenery sort: a list of %zu items went to the game's sort (over the limit or no "
          "memory), first time only",
          count);
    }
    reinterpret_cast<SortListFn>(loop_target)(first, last, depth);
    reinterpret_cast<FinishListSortFn>(final_target)(first, last);
  };
  if (count > LIST_SORT_CAP) {
    game_sort();
    return;
  }
  if (sort_scratch.capacity < count) {
    // Nothing is copied: the old buffer goes first, and the space is empty until the new one is there.
    delete[] sort_scratch.buffer;
    sort_scratch.buffer = nullptr;
    if constexpr (MUTANT != 16) {
      sort_scratch.capacity = 0;
    }
    // A power of two, so a list that grows a little each frame does not allocate each frame.
    const size_t capacity = std::bit_ceil(count);
    sort_scratch.buffer = list_sort_allocate(capacity * 2 * sizeof(SortPair));
    if (sort_scratch.buffer == nullptr) {
      if constexpr (MUTANT != 10) {
        game_sort();
      }
      return;
    }
    if constexpr (MUTANT != 14) {
      sort_scratch.capacity = static_cast<uint32_t>(capacity);
    }
  }

  // The reading pass: the keys beside their items, which bits any key has and which all have, and whether the list
  // is in order already. No counting here: each count would add a second chain of dependent loads and stores.
  auto* const pairs = reinterpret_cast<SortPair*>(sort_scratch.buffer);
  uint64_t any_key_bits = 0;
  uint64_t all_key_bits = ~uint64_t{0};
  uint64_t key_before = BEFORE_FIRST_KEY;
  bool in_order = true;
  for (size_t index = 0; index < count; ++index) {
    if (index + LIST_SORT_PREFETCH_DISTANCE < count) {
      _mm_prefetch(static_cast<const char*>(first[index + LIST_SORT_PREFETCH_DISTANCE]) + LIST_SORT_KEY_OFFSET,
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
  constexpr size_t DIGIT_VALUES = size_t{1} << LIST_SORT_DIGIT_BITS;
  constexpr uint64_t DIGIT_MASK = DIGIT_VALUES - 1;
  constexpr size_t MOST_DIGITS = (64 + LIST_SORT_DIGIT_BITS - 1) / LIST_SORT_DIGIT_BITS;
  const size_t digits = (span + LIST_SORT_DIGIT_BITS - 1) / LIST_SORT_DIGIT_BITS;
  // A key's varying bits from bit 0 and nothing else: the counts, the packed items and the pairs' passes must read
  // the same digits, and the last digit may reach past the span into bits that all keys share.
  const auto ordering_bits_of_key = [lowest, span_mask = ~uint64_t{0} >> (64 - span)](uint64_t key) {
    return (key >> lowest) & span_mask;
  };

  // The counting pass, over the pairs in cache: one count per digit of the varying bits. Even and odd items count
  // into tables of their own, so two items with the same digit in a row do not wait on one count's store.
  std::array<std::array<std::array<uint32_t, DIGIT_VALUES>, MOST_DIGITS>, LIST_SORT_COUNT_TABLES> counts;
  for (auto& table : counts) {
    std::memset(table.data(), 0, digits * sizeof(table[0]));
  }
  for (size_t index = 0; index < count; ++index) {
    const uint64_t ordering_bits = ordering_bits_of_key(pairs[index].key);
    auto& table = counts[index % LIST_SORT_COUNT_TABLES];
    for (size_t digit = 0; digit < digits; ++digit) {
      ++table[digit][(ordering_bits >> (digit * LIST_SORT_DIGIT_BITS)) & DIGIT_MASK];
    }
  }
  auto& digit_counts = counts[0];
  if constexpr (MUTANT != 4) {
    for (size_t table = 1; table < LIST_SORT_COUNT_TABLES; ++table) {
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
      const uint32_t shift = static_cast<uint32_t>(digit) * LIST_SORT_DIGIT_BITS;
      if (places[(ordering_bits_of(from[0]) >> shift) & DIGIT_MASK] == count) continue;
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

}  // namespace twattila::attila64_plugin
