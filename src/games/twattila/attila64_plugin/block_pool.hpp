/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <shared_mutex>

#include "battle_step.hpp"
#include "loader_api.h"

// The game's block pools: one allocator template of the game's, an object per list kind (the soldier draw instances:
// soldier_pool.hpp; the rigid and the decal lists: rigid_pool.hpp), each with its own block size. This is the one
// kernel their entry hooks share, a template on the block's data bytes and the object's address, so every object has
// its own state and its own code.
//
// The game gives each thread index a block of BLOCK_DATA bytes out of one chain and bumps inside it; a full block
// costs the pool's lock, one chain step and a store into the slot table, 8-byte slots side by side. Every call reads
// cache lines of the object that other threads write (the lock's line; in the rigid and decal objects also the line
// of `current`), so the threads of an add phase pass those lines around (a profile of a large battle: three of four
// samples of such an allocator sit behind such a load). An entry's replacement runs this for its object in its
// thread mode:
// - The bump (Allocate) is the game's arithmetic on this thread index's own cache line (ThreadBatch) and the block's
//   own `used` word. The pool no longer takes the game's lock.
// - A take is the game's chain step BLOCKS_PER_TAKE times under one lock of ours (TakeBatch), so the lock and the
//   shared `current` word are touched once per BLOCKS_PER_TAKE blocks. The batch's blocks are linked before the lock
//   is released and never relinked, so their owner walks them without the lock.
// - The game's slot holds the batch's first block (the token). The game's per-frame reset zeroes every slot before
//   the frame's first add, as it always did, and a slot that no longer holds the token starts a new batch: the reset,
//   the free and the teardown stay the game's own code, unchanged.
// What the game sees: every item at the game's offset inside its block, per thread index in the game's order (block
// n of that index, offset k x need). Which chain block a thread gets depends on thread timing, as in the game. The
// chain is at most BLOCKS_PER_TAKE - 1 blocks per thread index longer, once; the game's own walks free it.
// Every other mode and object, and every call until the game's start has checked the pool's code, object and list
// sort, is the game's own function, as a tail call that stands in the hooked function itself (PassesOn only says
// so): a guaranteed tail call inside an inlined function would become a plain call, with a frame of ours under the
// game's code.
//
// Prior art: per-thread caches refilled in batches from a shared pool under one lock (Berger et al., "Hoard", ASPLOS
// 2000; TCMalloc's thread caches; Leijen et al., "Mimalloc", MSR-TR-2019-18), and keeping data one thread writes off
// the lines others read (Intel's Optimization Reference Manual on false sharing). Ours: the batch is the game's own
// chain step repeated, and the token lives in the game's slot, so the game's reset still ends a batch; no new
// allocator.
namespace twattila::attila64_plugin::block_pool {

using battle_step::At;

inline constexpr uint32_t BLOCKS_PER_TAKE = 8;
inline constexpr uint32_t MAX_THREADS = 256;
// A pool's block, all from its one number: BLOCK_DATA data bytes, the next block's address at +BLOCK_DATA, the used
// word (a uint32_t) at +BLOCK_DATA + 8, BLOCK_DATA + 0x10 bytes from the heap.
// The pool object, each offset from the instruction of the soldier pool's per-thread path 0x353e800 that holds it
// (the other pools' paths are the same code with their own block size).
inline constexpr size_t POOL_HEAD = 0x8;           // the chain's first block (0x353e8ad)
inline constexpr size_t POOL_CURRENT = 0x10;       // the block last taken (0x353e8b4, 0x353e929)
inline constexpr size_t POOL_COUNT = 0x18;         // a uint32_t: the chain's length (0x353e8f5)
inline constexpr size_t POOL_MODE = 0x30;          // a byte: 0 = one thread, no lock (0x353dd80)
inline constexpr size_t POOL_INDEX_OBJECT = 0x38;  // gives the thread index; null = the locked path (0x353dd86)
inline constexpr size_t POOL_SLOT_COUNT = 0x44;    // a uint32_t: the slot table's size (the reset, 0x3418525)
inline constexpr size_t POOL_SLOTS = 0x48;         // the slot table: a block pointer per thread index (0x353e82d)
// The game's heap function, as the chain step calls it (0x353e8d0: edi = bytes, esi = 0); it throws on no memory.
inline constexpr uintptr_t HEAP_ALLOCATE = 0x525f10;

// A pool entry (rdi pool, rsi size, edx align log2 -> rax), noexcept as hooks.hpp's game prototypes.
using PoolFn = void*(ATTILA64_GAME_CALL*)(void* pool, uint64_t size, uint32_t align_log2) noexcept;
// The index object's second virtual (0x353e827 `call [rax + 8]`): this thread's index, stable per thread.
using ThreadIndexFn = uint32_t(ATTILA64_GAME_CALL*)(void* index_object) noexcept;
using HeapFn = uint8_t*(ATTILA64_GAME_CALL*)(uint64_t bytes, uint32_t heap) noexcept;
// A list sort's two parts, as a list's prepare calls them: the game-start probes.
using ListSortFn = void(ATTILA64_GAME_CALL*)(void** first, void** last, uint64_t depth) noexcept;
using ListSortFinishFn = void(ATTILA64_GAME_CALL*)(void** first, void** last) noexcept;

// The chain lock stands in for the game's lock of its pool: every take of blocks, and nothing else. What it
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
// Each read on every call of its entry and written only by the pool's step, at init (WayBack, one per hooked entry)
// and at the game's start (Review, one per object): never beside state that is written in battle.
struct alignas(64) Review {
  // The game's start checked the code, the object and the list sort; until then every call is the game's function.
  std::atomic<bool> reviewed = false;
};
struct alignas(64) WayBack {
  PoolFn original = nullptr;  // the loader's way back into the game's entry
};
// One of each per pool object: constant-initialized, no guard on any path.
template <uint32_t BLOCK_DATA, uintptr_t POOL>
static ChainLock chain_lock;
template <uint32_t BLOCK_DATA, uintptr_t POOL>
static std::array<ThreadBatch, MAX_THREADS> batches;
template <uint32_t BLOCK_DATA, uintptr_t POOL>
static Review review;

// The game-start probes' records, static for the process and shared by the pools (the probes run one after the
// other): a sort that another mod put there may remember the last range it sorted, so a probe list must never
// become the address of a list of the game's. Two record counts (each side of such a sort's switch between its two
// methods), each at two address layouts.
inline constexpr std::array<uint32_t, 2> PROBE_COUNTS = {24, 300};
inline constexpr size_t PROBE_RECORD_STRIDE = 0x110;  // the largest item of the pools (a soldier instance) and a gap
inline constexpr uint32_t PROBE_LAYOUTS = 2;
struct ProbeLists {
  alignas(16) std::array<std::array<uint8_t, PROBE_COUNTS[1] * PROBE_RECORD_STRIDE>, PROBE_COUNTS.size() * PROBE_LAYOUTS>
      records;
  std::array<std::array<void*, PROBE_COUNTS[1]>, PROBE_COUNTS.size() * PROBE_LAYOUTS> lists;
};
static_assert(PROBE_COUNTS[0] <= PROBE_COUNTS[1], "the larger count sizes the storage");
static ProbeLists probe_lists;

// A batch for `mine`: BLOCKS_PER_TAKE blocks off the chain, the game's chain step (0x353e8ad..0x353e929) that many
// times with `current` kept in a local and stored once, and the batch's first block into the game's slot.
// Out of line on purpose, one function per object: the lock and the heap calls stay out of the frameless hot
// function, and a profile counts this path by its own code range (the init line prints it).
template <uint32_t BLOCK_DATA, uintptr_t POOL>
[[gnu::noinline, gnu::cold]] static void TakeBatch(uint8_t** slot, ThreadBatch* mine) noexcept {
  void* pool = reinterpret_cast<void*>(POOL);
  const std::unique_lock lock(chain_lock<BLOCK_DATA, POOL>.chain);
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

// True: this call is the game's own function, which the hooked function then tail-calls itself. Another object, an
// object the game's start has not reviewed (or turned off), and every mode but the thread mode.
template <uint32_t BLOCK_DATA, uintptr_t POOL>
[[nodiscard, gnu::always_inline]] static inline bool PassesOn(void* pool) noexcept {
  return reinterpret_cast<uintptr_t>(pool) != POOL || !review<BLOCK_DATA, POOL>.reviewed.load(std::memory_order_relaxed)
         || At<uint8_t>(pool, POOL_MODE) == 0 || At<void*>(pool, POOL_INDEX_OBJECT) == nullptr
         || At<uint32_t>(pool, POOL_SLOT_COUNT) > MAX_THREADS;
}

// The kernel, for a call PassesOn turned down. Every statement is the game's per-thread path 0x353e800, cited. The
// index call and, in TakeBatch, the heap call run game code under a frame of ours: no frame above a pool's entry
// catches (the generator's catch gate on each site, hooks.hpp), so an exception there ends the game as it would
// without the hook.
template <uint32_t BLOCK_DATA, uintptr_t POOL>
[[nodiscard, gnu::always_inline]] static inline void* Allocate(void* pool, uint64_t size, uint32_t align_log2) noexcept {
  // 0x353e811..0x353e81d: shl eax, cl (the count's low 5 bits); movsxd; add.
  const int64_t align = static_cast<int32_t>(1u << (align_log2 & 31));
  const uint64_t need = size + static_cast<uint64_t>(align);
  // 0x353e820..0x353e82a: the game's own index call.
  void* index_object = At<void*>(pool, POOL_INDEX_OBJECT);
  const uint32_t thread_index = battle_step::Slot<ThreadIndexFn>(index_object, 1)(index_object);
  uint8_t** slot = At<uint8_t**>(pool, POOL_SLOTS) + thread_index;
  ThreadBatch* mine = &batches<BLOCK_DATA, POOL>[thread_index];
  if (mine->token == nullptr || *slot != mine->token) {
    TakeBatch<BLOCK_DATA, POOL>(slot, mine);
  } else if (need > static_cast<uint64_t>(BLOCK_DATA - mine->used)) {  // 0x353e841..0x353e84b, an unsigned compare
    if (mine->block == mine->last) {
      TakeBatch<BLOCK_DATA, POOL>(slot, mine);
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

}  // namespace twattila::attila64_plugin::block_pool
