/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <shared_mutex>

#include "battle_step.hpp"
#include "loader_api.h"
#include "node_clears.hpp"
#include "sites.h"

// The soldier pool: the game's allocator of soldier draw instances (the object at POOL, entry 0x353dd70), with its
// per-thread path off the lines every thread writes, and its blocks taken BLOCKS_PER_TAKE at a time.
//
// The game gives each thread index a block of BLOCK_DATA bytes out of one chain and bumps inside it; a full block
// costs the pool's lock, one chain step and a store into the slot table, 8-byte slots side by side. Every call reads
// the object's second cache line, which every lock and unlock writes, so the threads of a soldier add phase pass
// those lines around (a profile of a large battle: four of five samples of the allocator sit behind such a load).
// PoolEntry replaces the entry for this one object in its thread mode:
// - Its bump is the game's arithmetic on this thread index's own cache line (ThreadBatch) and the block's own `used`
//   word. It reads the object's second line, which nobody writes any more: this pool no longer takes the game's lock.
// - A take is the game's chain step BLOCKS_PER_TAKE times under one lock of ours (TakeBatch), so the lock and the
//   shared `current` word are touched once per BLOCKS_PER_TAKE blocks. The batch's blocks are linked before the lock
//   is released and never relinked, so their owner walks them without the lock.
// - The game's slot holds the batch's first block (the token). The game's per-frame reset zeroes every slot before
//   the frame's first add, as it always did, and a slot that no longer holds the token starts a new batch: the reset,
//   the free and the teardown stay the game's own code, unchanged.
// What the game sees: every instance at the game's offset inside its block, per thread index in the game's order
// (block n of that index, offset k x need). Which chain block a thread gets depends on thread timing, as in the game.
// The chain is at most BLOCKS_PER_TAKE - 1 blocks per thread index longer, once; the game's own walks free it.
// Nothing orders or hashes instance addresses: the list sort compares the key at +0x78 and list positions (the two
// callers' code is held below; the sort that runs, the game's or another mod's, is probed at every game start with
// the same records at two address layouts: main.cpp).
// Every other mode and object, and every call until the game's start has checked all of this, is the game's own
// function, as a tail call.
//
// Prior art: per-thread caches refilled in batches from a shared pool under one lock (Berger et al., "Hoard", ASPLOS
// 2000; TCMalloc's thread caches; Leijen et al., "Mimalloc", MSR-TR-2019-18), and keeping data one thread writes off
// the lines others read (Intel's Optimization Reference Manual on false sharing). Ours: the batch is the game's own
// chain step repeated, and the token lives in the game's slot, so the game's reset still ends a batch; no new
// allocator.
namespace twattila::attila64_plugin::soldier_pool {

using battle_step::At;

inline constexpr uint32_t BLOCKS_PER_TAKE = 8;
inline constexpr uint32_t MAX_THREADS = 256;
// The game's block for this pool, all from one number: BLOCK_DATA data bytes, the next block's address at
// +BLOCK_DATA, the used word (a uint32_t) at +BLOCK_DATA + 8, BLOCK_DATA + 0x10 bytes from the heap.
inline constexpr uint32_t BLOCK_DATA = 0xf78;
inline constexpr uintptr_t POOL = 0x52700d0;
// The pool object, each offset from the instruction of the per-thread path 0x353e800 that holds it.
inline constexpr size_t POOL_HEAD = 0x8;           // the chain's first block (0x353e8ad)
inline constexpr size_t POOL_CURRENT = 0x10;       // the block last taken (0x353e8b4, 0x353e929)
inline constexpr size_t POOL_COUNT = 0x18;         // a uint32_t: the chain's length (0x353e8f5)
inline constexpr size_t POOL_MODE = 0x30;          // a byte: 0 = one thread, no lock (0x353dd80)
inline constexpr size_t POOL_INDEX_OBJECT = 0x38;  // gives the thread index; null = the locked path (0x353dd86)
inline constexpr size_t POOL_SLOT_COUNT = 0x44;    // a uint32_t: the slot table's size (the reset, 0x3418525)
inline constexpr size_t POOL_SLOTS = 0x48;         // the slot table: a block pointer per thread index (0x353e82d)
// The object's first word once the game's static init has run: its table, whose first slot is the per-thread path.
inline constexpr uint32_t POOL_TABLE = 0x3c7fc10;
// The game's heap function, as the chain step calls it (0x353e8d0: edi = bytes, esi = 0); it throws on no memory.
inline constexpr uintptr_t HEAP_ALLOCATE = 0x525f10;
// The list sort's two parts, as the lists' two callers call them (0x34183bf / 0x34183ca): the game-start probe.
inline constexpr uintptr_t LIST_SORT = 0x353e120;
inline constexpr uintptr_t LIST_SORT_FINISH = 0x353e470;

// The pool entry (0x353dd70: rdi pool, rsi size, edx align log2 -> rax), noexcept as hooks.hpp's game prototypes.
using PoolFn = void*(ATTILA64_GAME_CALL*)(void* pool, uint64_t size, uint32_t align_log2) noexcept;
// The index object's second virtual (0x353e827 `call [rax + 8]`): this thread's index, stable per thread.
using ThreadIndexFn = uint32_t(ATTILA64_GAME_CALL*)(void* index_object) noexcept;
using HeapFn = uint8_t*(ATTILA64_GAME_CALL*)(uint64_t bytes, uint32_t heap) noexcept;
using ListSortFn = void(ATTILA64_GAME_CALL*)(void** first, void** last, uint64_t depth) noexcept;
using ListSortFinishFn = void(ATTILA64_GAME_CALL*)(void** first, void** last) noexcept;

// The game code all of the above is read from, as FNV-1a (64 bits) of its bytes in memory: the entry after the bytes
// the hook replaces, the unlocked block path, the per-thread path, the per-frame reset and the list merge (both
// node_clears.hpp's own rows), the free and its caller, the setup, the teardown with its rebuild, the pool's own
// teardown, the pool's static init, the two add sites (object, size, alignment), the two key writes (no address bit
// in a key), and the two sort callers from the list load to the end of their copy loops (a list is sorted only
// through the two sort entries and copied on in list order). The sort bodies are not in: another mod may stand
// there, and what runs there is probed.
inline constexpr std::array<battle_step::CodeRange, 17> CODE_RANGES = {{
    {.address = 0x353dd75, .length = 0xe7, .hash = 0x677f61173f1fcd69},
    {.address = 0x353de60, .length = 0xdf, .hash = 0x82aa40d91b6f73b7},
    {.address = 0x353e800, .length = 0x192, .hash = 0xd7861e9616f90700},
    node_clears::CODE_RANGES[1],
    node_clears::CODE_RANGES[4],
    {.address = 0x34f40d0, .length = 0xe6, .hash = 0x91d7bb8339bdb568},
    {.address = 0x34185e0, .length = 0xc, .hash = 0x94663e96fd10436a},
    {.address = 0x34f3940, .length = 0x2e0, .hash = 0xfe3d3e44c3e6da69},
    {.address = 0x34f3c20, .length = 0x4a4, .hash = 0x3c3ef2ef4eb2fbc9},
    {.address = 0x351eea0, .length = 0x88, .hash = 0x3781dc8c5e8f79c9},
    {.address = 0x4d5930, .length = 0xa7, .hash = 0xe06a4eeed4857893},
    {.address = 0x341877f, .length = 0x14, .hash = 0x8b6064047ee4cf73},
    {.address = 0x3418970, .length = 0x14, .hash = 0xa1b1259f86c1aabc},
    {.address = 0x3418b84, .length = 0x3e, .hash = 0x2a5787d38929855e},
    {.address = 0x3418ee1, .length = 0x95, .hash = 0xa4d83ebaefbeb15d},
    {.address = 0x34183a2, .length = 0x64, .hash = 0xd72a4a21a08ae8b7},
    {.address = 0x341845a, .length = 0x7f, .hash = 0xccf08428e393fc29},
}};
static_assert(node_clears::CODE_RANGES[1].address == 0x3418500 && node_clears::CODE_RANGES[4].address == 0x353df40,
              "the two rows taken from node_clears.hpp are the soldier meshes' reset and merge");
static_assert(std::ranges::all_of(CODE_RANGES, [](const battle_step::CodeRange& range) { return range.length > 0; }));
// The pool's site (sites.h, generated outside SITES) against the table: patcher.hpp's overlap rule looks at SITES only.
static_assert(std::ranges::none_of(SITES, [](const Site& site) {
  return site.address < SITE.address + SITE.length + SITE_MARGIN && site.address + site.length + SITE_MARGIN > SITE.address;
}), "no site of SITES within the pool site's window: one's write would be the other's NEIGHBOUR");
// And no SITES row inside a hashed range (every SITE_CALL site is one): a row that wrote there would turn the pool off
// at the game's start with one "game code differs" line; a change that adds such a site stops here instead. The sqrt
// sites are no SITES rows: the init's check of the same ranges, after they are written, refuses the pool for one.
static_assert(std::ranges::none_of(SITES, [](const Site& site) {
  return std::ranges::any_of(CODE_RANGES, [&site](const battle_step::CodeRange& range) {
    return site.address < range.address + range.length && site.address + site.length > range.address;
  });
}), "no site of SITES inside the pool's hashed code ranges");
// The table slot the entry's thread mode jumps through: the per-thread path.
inline constexpr std::array<battle_step::TableWord, 1> TABLE_WORDS = {{{.address = POOL_TABLE, .value = 0x353e800}}};
// The object's first word, at the game's start only (the game's static init stores it).
inline constexpr std::array<battle_step::TableWord, 1> OBJECT_WORDS = {{{.address = POOL, .value = POOL_TABLE}}};
// One whole string in the DLL file for every check of the pool (battle_step.hpp CheckCodeRanges: two conversions).
inline constexpr char CODE_LINE[] = "renodx_attila64: soldier pool: game code differs (%#x+%#x)";

// The chain lock stands in for the game's lock of this pool: every take of blocks, and nothing else. What it
// protects is the game's chain (the object's head, current and count, the blocks' links), in game memory.
struct alignas(64) ChainLock {
  std::shared_mutex chain;
};
// One per thread index (the game's index; one thread per index is the game's own contract for its slot table).
struct alignas(64) ThreadBatch {
  uint8_t* token = nullptr;  // the batch's first block; equals the game's slot until the game's reset zeroes it
  uint8_t* block = nullptr;  // the block being filled
  uint8_t* last = nullptr;   // the batch's last block
  uint32_t used = 0;         // the block's used word, kept here so the hot path reads only this line
};
static_assert(sizeof(ThreadBatch) == 64 && alignof(ThreadBatch) == 64, "one thread index per cache line");
// Read on every call, written only by the pool's step at init (`original`) and at the game's start (`reviewed`):
// never beside state that is written in battle.
struct alignas(64) Review {
  // The game's start checked the code, the object and the list sort; until then every call is the game's function.
  std::atomic<bool> reviewed = false;
  PoolFn original = nullptr;  // the loader's way back into the game's entry
};
static ChainLock chain_lock;
static std::array<ThreadBatch, MAX_THREADS> batches;
static Review review;

// The game-start probe's records, static for the process: a sort that another mod put there may remember the last
// range it sorted, so a probe list must never become the address of a list of the game's. Two record counts (each
// side of that sort's switch between its two methods), each at two address layouts.
inline constexpr std::array<uint32_t, 2> PROBE_COUNTS = {24, 300};
inline constexpr size_t PROBE_RECORD_BYTES = 0x108;  // a soldier instance (the add sites' size)
inline constexpr size_t PROBE_RECORD_STRIDE = 0x110;
inline constexpr size_t PROBE_KEY = 0x78;  // the instance's sort key, a uint64_t
inline constexpr uint32_t PROBE_LAYOUTS = 2;
static_assert(PROBE_RECORD_STRIDE >= PROBE_RECORD_BYTES && PROBE_KEY + sizeof(uint64_t) <= PROBE_RECORD_BYTES);
struct ProbeLists {
  alignas(16) std::array<std::array<uint8_t, PROBE_COUNTS[1] * PROBE_RECORD_STRIDE>, PROBE_COUNTS.size() * PROBE_LAYOUTS>
      records;
  std::array<std::array<void*, PROBE_COUNTS[1]>, PROBE_COUNTS.size() * PROBE_LAYOUTS> lists;
};
static_assert(PROBE_COUNTS[0] <= PROBE_COUNTS[1], "the larger count sizes the storage");
static ProbeLists probe_lists;

[[nodiscard]] static bool CheckGameCode(const LoaderApi& loader) noexcept {
  return battle_step::CheckCodeRanges(CODE_RANGES, TABLE_WORDS, CODE_LINE, loader);
}

// A batch for `mine`: BLOCKS_PER_TAKE blocks off the chain, the game's chain step (0x353e8ad..0x353e929) that many
// times with `current` kept in a local and stored once, and the batch's first block into the game's slot.
// Out of line on purpose, although PoolEntry is its only caller: the lock and the heap calls stay out of the
// frameless hot function, and a profile counts this path by its own code range (the init line prints it).
[[gnu::noinline, gnu::cold]] static void TakeBatch(void* pool, uint8_t** slot, ThreadBatch* mine) noexcept {
  const std::unique_lock lock(chain_lock.chain);
  // 0x353e8d0..0x353e8e7 / 0x353e8fa..0x353e911: a block from the game's heap, its link and its used word zeroed.
  const auto new_block = []() __attribute__((always_inline)) {
    uint8_t* block = reinterpret_cast<HeapFn>(HEAP_ALLOCATE)(BLOCK_DATA + 0x10, 0);
    At<uint8_t*>(block, BLOCK_DATA) = nullptr;
    At<uint32_t>(block, BLOCK_DATA + 8) = 0;
    return block;
  };
  uint8_t* current = At<uint8_t*>(pool, POOL_CURRENT);
  uint8_t* first = nullptr;
  for (uint32_t taken = 0; taken < BLOCKS_PER_TAKE; ++taken) {
    uint8_t* block = nullptr;
    if (At<uint8_t*>(pool, POOL_HEAD) == nullptr) {
      block = new_block();
      At<uint8_t*>(pool, POOL_HEAD) = block;
      ++At<uint32_t>(pool, POOL_COUNT);
    } else {
      // A block the chain already has keeps its used word until its owner steps into it: only this pool's code
      // reads the word, and a block never stepped into stays as the game leaves it.
      block = At<uint8_t*>(current, BLOCK_DATA);
      if (block == nullptr) {
        block = new_block();
        At<uint8_t*>(current, BLOCK_DATA) = block;
        ++At<uint32_t>(pool, POOL_COUNT);
      }
    }
    if (taken == 0) {
      first = block;
    }
    current = block;
  }
  At<uint8_t*>(pool, POOL_CURRENT) = current;
  *slot = first;
  *mine = {.token = first, .block = first, .last = current, .used = 0};
}

// The pool entry's replacement. Every statement of the kernel is the game's per-thread path 0x353e800, cited; the
// pass-through is a tail call (no frame of ours while the game's own code runs). The index call and, in TakeBatch,
// the heap call run game code under a frame of ours: no frame above the entry catches (the generator's catch gate
// on the site, hooks.hpp), so an exception there ends the game as it would without the hook. Not declared noexcept,
// as hooks.hpp's entries are not: the compiler refuses a guaranteed tail call inside a noexcept function's scope.
static ATTILA64_GAME_CALL void* PoolEntry(void* pool, uint64_t size, uint32_t align_log2) {
  if (!review.reviewed.load(std::memory_order_relaxed)
      || reinterpret_cast<uintptr_t>(pool) != POOL
      || At<uint8_t>(pool, POOL_MODE) == 0 || At<void*>(pool, POOL_INDEX_OBJECT) == nullptr
      || At<uint32_t>(pool, POOL_SLOT_COUNT) > MAX_THREADS) {
    [[clang::musttail]] return review.original(pool, size, align_log2);
  }
  // 0x353e811..0x353e81d: shl eax, cl (the count's low 5 bits); movsxd; add.
  const int64_t align = static_cast<int32_t>(1u << (align_log2 & 31));
  const uint64_t need = size + static_cast<uint64_t>(align);
  // 0x353e820..0x353e82a: the game's own index call.
  void* index_object = At<void*>(pool, POOL_INDEX_OBJECT);
  const uint32_t thread_index = battle_step::Slot<ThreadIndexFn>(index_object, 1)(index_object);
  uint8_t** slot = At<uint8_t**>(pool, POOL_SLOTS) + thread_index;
  ThreadBatch* mine = &batches[thread_index];
  if (mine->token == nullptr || *slot != mine->token) {
    TakeBatch(pool, slot, mine);
  } else if (need > static_cast<uint64_t>(BLOCK_DATA - mine->used)) {  // 0x353e841..0x353e84b, an unsigned compare
    if (mine->block == mine->last) {
      TakeBatch(pool, slot, mine);
    } else {
      // Inside our batch: linked at take time, never relinked. The game zeroes the used word at its take (0x353e8c4).
      mine->block = At<uint8_t*>(mine->block, BLOCK_DATA);
      mine->used = 0;
    }
  }
  // After a take the game bumps with no room check (0x353e93d..); so does this.
  // 0x353e948..0x353e961: the address, rounded up to the alignment.
  auto address = reinterpret_cast<uintptr_t>(mine->block) + mine->used;
  if ((address & static_cast<uintptr_t>(align - 1)) != 0) {
    address = (address & static_cast<uintptr_t>(-align)) + static_cast<uintptr_t>(align);
  }
  // 0x353e964 (a 32-bit add) and 0x353e967: the block's own word, as the game leaves it.
  mine->used = static_cast<uint32_t>(mine->used + need);
  At<uint32_t>(mine->block, BLOCK_DATA + 8) = mine->used;
  return reinterpret_cast<void*>(address);
}

}  // namespace twattila::attila64_plugin::soldier_pool
