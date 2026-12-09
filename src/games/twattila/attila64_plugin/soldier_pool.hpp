/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

#include "battle_step.hpp"
#include "block_pool.hpp"
#include "loader_api.h"
#include "node_clears.hpp"
#include "sites.h"

// The soldier pool: the game's allocator of soldier draw instances (the object at POOL, entry 0x353dd70), with its
// per-thread path off the lines every thread writes, and its blocks taken block_pool::BLOCKS_PER_TAKE at a time:
// block_pool.hpp's kernel for this one object (what it does, what the game sees, prior art: there). Every call reads
// the object's second cache line, which every lock and unlock of the game's writes and ours no longer does (a
// profile of a large battle: four of five samples of the allocator sit behind such a load).
// Nothing orders or hashes instance addresses: the list sort compares the key at +0x78 and list positions (the two
// callers' code is held below; the sort that runs, the game's or another mod's, is probed at every game start with
// the same records at two address layouts: main.cpp).
namespace twattila::attila64_plugin::soldier_pool {

// The game's block for this pool (block_pool.hpp: the block's layout from this one number).
inline constexpr uint32_t BLOCK_DATA = 0xf78;
inline constexpr uintptr_t POOL = 0x52700d0;
// The object's first word once the game's static init has run: its table, whose first slot is the per-thread path.
inline constexpr uint32_t POOL_TABLE = 0x3c7fc10;
// The list sort's two parts, as the lists' two callers call them (0x34183bf / 0x34183ca): the game-start probe.
inline constexpr uintptr_t LIST_SORT = 0x353e120;
inline constexpr uintptr_t LIST_SORT_FINISH = 0x353e470;

// A soldier instance (the add sites' size) and its sort key, a uint64_t: the game-start probe's records.
inline constexpr size_t PROBE_RECORD_BYTES = 0x108;
inline constexpr size_t PROBE_KEY = 0x78;
static_assert(block_pool::PROBE_RECORD_STRIDE >= PROBE_RECORD_BYTES && PROBE_KEY + sizeof(uint64_t) <= PROBE_RECORD_BYTES);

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

// The loader's way back into the game's entry (0x353dd70), set by the pool's step at init.
static block_pool::WayBack way_back;

// The pool entry's replacement: the game's own function by a tail call from this function itself (no frame of ours
// while the game's own code runs), else block_pool.hpp's kernel for this object. Not declared noexcept, as hooks.hpp's
// entries are not: the compiler refuses a guaranteed tail call inside a noexcept function's scope.
static ATTILA64_GAME_CALL void* PoolEntry(void* pool, uint64_t size, uint32_t align_log2) {
  if (block_pool::PassesOn<BLOCK_DATA, POOL>(pool)) {
    [[clang::musttail]] return way_back.original(pool, size, align_log2);
  }
  return block_pool::Allocate<BLOCK_DATA, POOL>(pool, size, align_log2);
}

}  // namespace twattila::attila64_plugin::soldier_pool
