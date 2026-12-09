/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "battle_step.hpp"
#include "fatigue_memo.h"
#include "hooks.hpp"
#include "loader_api.h"

// The fatigue memo: the battle step asks the game's fatigue-effect table for the record of (fatigue level, stat) per
// entity and tick, and the game answers with a linear walk over the table's records. The table is built once per
// database object and published once; nothing writes it or its records again until the databases' free (the game's
// start, before any battle, and its exit). So the walk's answer for a key never changes between the table's
// publication and that free, and the memo hands back the game's own first answer: the same pointer, bit for bit
// (D. Michie, "Memo functions and machine learning", Nature 218, 1968).
// Two entry hooks through the loader: the lookup (its handler answers from the memo, or calls the game's function and
// keeps what it said) and the databases' free (its handler ends the memo's generation before the game frees anything).
// The memo never works out a match itself, and it stores nothing for a key outside its slots, a table it has not
// adopted, or a pointer that does not fit in 48 bits: those calls are the game's function alone.
// The memo is identical for every order of calls in which no lookup runs while the game's free runs (from its hook
// to its end): the game frees its tables only at its start, before any battle, and at its exit. A lookup inside that
// span, or one whose caller fetched the table before it, is the game racing its own free, or using freed memory.
namespace twattila::attila64_plugin::fatigue_memo {

// The keys the memo holds: the game asks for fatigue 0..6 and the stats 0, 6, 9 and 24 (read from its callers).
inline constexpr uint32_t FATIGUE_COUNT = 8;
inline constexpr uint32_t STAT_COUNT = 32;
// A word of the memo: a generation (16 bits, 1..LAST_GENERATION) above a pointer (48 bits).
inline constexpr uint32_t POINTER_BITS = 48;
inline constexpr uint64_t POINTER_MASK = (uint64_t{1} << POINTER_BITS) - 1;
inline constexpr uint64_t LAST_GENERATION = 0xffff;

// The game's two functions. The lookup throws nothing (a leaf without a call); the free runs after a tail call, so
// no frame of ours is under it.
using LookupFn = const void*(ATTILA64_GAME_CALL*)(const void* table, uint32_t fatigue, uint32_t stat) noexcept;
using TablesFreeFn = void(ATTILA64_GAME_CALL*)(void* databases) noexcept;

// The third stated exception to one lock per logical state (the others: hooks.hpp CallbackScope and the scales,
// plugin_block.h), pending its timing: the lookup runs per entity on the game's threads, and a shared lock adds two
// interlocked operations to each call. Whether that cost matters is not measured yet: fatigue_memo_test -bench
// times the game's lookup, this form and a locked one, and when the locked one meets the bar written there, the
// lock is used and this exception goes. The invariant that stands in for the lock: a slot tagged g was computed by
// the game's lookup over the table adopted in g, the free's hook ends g before the game frees that table, and no
// lookup runs from that hook to the free's end (the game's own lifecycle, above). A slot's tag and pointer are one
// aligned word, so no reader sees half of one; every fill of a slot within one generation stores the same word.
// Version tags against a reused address: R. K. Treiber, IBM RJ 5118, 1986. Every access uses the default memory
// order.
// One struct of whole cache lines, so no other plugin data that is written shares a line with it. The slots are
// stat-major: each stat's eight fatigue levels are one line.
struct alignas(64) State {
  // generation << 48 | record, the record null when the table has none for the key; 0 = not filled (no generation 0).
  std::array<std::atomic<uint64_t>, size_t{STAT_COUNT} * FATIGUE_COUNT> slots = {};
  // generation << 48 | the adopted table, the table part 0 until a lookup adopts one.
  std::atomic<uint64_t> owner = uint64_t{1} << POINTER_BITS;
  // What to call for each hooked function (the loader's trampoline), set at init with its hook.
  std::array<void*, ENTRY_COUNT> originals = {};
  // The plugin's own gate, not the add-on's hooks_wanted: set once at init, after both hooks are in, the held code
  // compared and the lookup's original probed; cleared for good when the game-start check finds a change. The free's
  // handler does not read it: a free while it is clear must still end the generation.
  std::atomic_bool on = false;
  std::atomic_bool table_logged = false;
};
static State state;

// The first address where the memo's code is not as expected: each site against `site_bytes` (the game's at init,
// what the hook left at the game's start), then the held code against its hash. 0: all as expected.
[[nodiscard]] static uint32_t ChangedCode(const std::array<const uint8_t*, ENTRY_COUNT>& site_bytes) noexcept {
  for (size_t entry = 0; entry < ENTRY_COUNT; ++entry) {
    const uint32_t address = ENTRY_SITES[entry].address;
    if (std::memcmp(reinterpret_cast<const void*>(uintptr_t{address}), site_bytes[entry], ENTRY_BYTES) != 0) {
      return address;
    }
  }
  for (const HeldCode& held : HELD_CODE) {
    if (battle_step::Fnv1a<uint64_t>(reinterpret_cast<const uint8_t*>(uintptr_t{held.lo}), held.hi - held.lo)
        != held.hash) {
      return held.lo;
    }
  }
  return 0;
}

// The hooks call only noexcept functions; they are not marked noexcept themselves because clang cannot compile a
// guaranteed tail call out of a noexcept body (hooks.hpp).
static ATTILA64_GAME_CALL const void* LookupEntry(const void* table, uint32_t fatigue, uint32_t stat) {
  const auto original = reinterpret_cast<LookupFn>(state.originals[ENTRY_LOOKUP]);
  const auto table_bits = reinterpret_cast<uintptr_t>(table);
  if (!state.on.load() || fatigue >= FATIGUE_COUNT || stat >= STAT_COUNT || table_bits == 0
      || table_bits > POINTER_MASK) {
    [[clang::musttail]] return original(table, fatigue, stat);
  }
  uint64_t owner = state.owner.load();
  // No table yet in this generation: this one is adopted. A thread that loses the exchange gets the winner's word
  // and goes on with it.
  if ((owner & POINTER_MASK) == 0 && state.owner.compare_exchange_strong(owner, owner | table_bits)) {
    owner |= table_bits;
    if (!state.table_logged.exchange(true)) {
      uint32_t record_count = 0;
      std::memcpy(&record_count, static_cast<const uint8_t*>(table) + TABLE_COUNT, sizeof(record_count));
      loader->log("renodx_attila64: fatigue memo: table set (%u records; thread %lu)", record_count,
                  GetCurrentThreadId());
    }
  }
  if ((owner & POINTER_MASK) != table_bits) {
    [[clang::musttail]] return original(table, fatigue, stat);
  }
  std::atomic<uint64_t>& slot = state.slots[(size_t{stat} * FATIGUE_COUNT) + fatigue];
  const uint64_t generation = owner & ~POINTER_MASK;
  if (const uint64_t filled = slot.load(); (filled & ~POINTER_MASK) == generation) {
    return reinterpret_cast<const void*>(filled & POINTER_MASK);
  }
  // The generation was read before the game's walk: a free in between leaves this fill with an ended generation's
  // tag, which no later lookup matches.
  const void* record = original(table, fatigue, stat);
  if (const auto record_bits = reinterpret_cast<uintptr_t>(record); record_bits <= POINTER_MASK) {
    slot.store(generation | record_bits);
  }
  return record;
}

// No gate: always the next generation without a table and every slot empty, before the game frees anything. The
// game's free runs on its main thread only (its start and its exit), so no second free writes between the load and
// the store. The owner's other writer is an adoption's compare-exchange: an adoption that races the free is lost,
// and its fills carry the ended generation.
static ATTILA64_GAME_CALL void TablesFreeEntry(void* databases) {
  const uint64_t generation = state.owner.load() >> POINTER_BITS;
  state.owner.store(((generation == LAST_GENERATION) ? 1 : (generation + 1)) << POINTER_BITS);
  for (std::atomic<uint64_t>& slot : state.slots) {
    slot.store(0);
  }
  [[clang::musttail]] return reinterpret_cast<TablesFreeFn>(state.originals[ENTRY_TABLES_FREE])(databases);
}

// Each site's hook, by EntryLabel.
static_assert(ENTRY_TABLES_FREE == 0 && ENTRY_LOOKUP == 1 && ENTRY_COUNT == 2);
static const std::array<void*, ENTRY_COUNT> HOOKS = {reinterpret_cast<void*>(&TablesFreeEntry),
                                                     reinterpret_cast<void*>(&LookupEntry)};

}  // namespace twattila::attila64_plugin::fatigue_memo
