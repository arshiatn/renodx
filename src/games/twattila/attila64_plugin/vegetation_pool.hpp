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

// The vegetation pool: the game's allocator of the draw items of trees and bushes (the vegetation list, the object
// at POOL). Its entry (0x3542c30) is the grass list's too: VegetationEntry replaces the entry, runs block_pool.hpp's
// kernel for the vegetation object (what the kernel does, what the game sees, prior art: there) and passes every
// other object on. Every call of the game's own path reads the mode byte on the cache line of the chain's `current`
// word, which every take of a block writes, and the index object and the slot table's pointer beside the lock; ours
// stores `current` once per block_pool::BLOCKS_PER_TAKE blocks and takes no lock of the game's.
// The grass list stays the game's, by a tail call: its sort orders equal keys by item address, so which block an
// item lies in shows in its draw order.
// Nothing orders or hashes vegetation item addresses: the list sort compares the uint64_t key at +0 and then the
// float at +8, both through the list's item pointers, and no key holds address bits (the key writes are held below);
// the list's other readers are the renderer's draw lists. The sort that runs, the game's or another one at the same
// entries, is probed at every game start with the same records at two address layouts (main.cpp).
namespace twattila::attila64_plugin::vegetation_pool {

// The game's block for this pool (block_pool.hpp: the block's layout from this one number).
inline constexpr uint32_t BLOCK_DATA = 0xfc0;
inline constexpr uintptr_t POOL = 0x526ff08;
// The object's first word once the game's static init has run: its table, whose first slot is the per-thread path
// (0x35462f0).
inline constexpr uint32_t POOL_TABLE = 0x3c80da0;
// The list sort's two parts, as the list's one prepare calls them (0x351720d / 0x3517218): ascending by the key,
// then ascending by the float.
inline constexpr uintptr_t LIST_SORT = 0x35247b0;
inline constexpr uintptr_t LIST_SORT_FINISH = 0x35248b0;

// The game-start probe's records: a vegetation item (0xc0 bytes, the add sites' size) with its two keys; the serial
// number lies where the sort does not read.
inline constexpr size_t PROBE_KEY = 0x0;      // a uint64_t, compared first
inline constexpr size_t PROBE_DEPTH = 0x8;    // a float
inline constexpr size_t PROBE_SERIAL = 0x10;  // a uint32_t
static_assert(block_pool::PROBE_RECORD_STRIDE >= 0xc0);

// The game code all of the above is read from, as FNV-1a (64 bits) of its bytes in memory. In order: the entry after
// the bytes the hook replaces, the unlocked block path, the per-thread path and the block free; the three add sites
// of the vegetation list and the grass list's one (object, size, alignment), each exactly its 20 bytes; the per-frame
// reset (node_clears.hpp's own row); the list's free and the stub that is its only way in; the list's teardown with
// its rebuild and its setup (the mode inputs change only there); the list's prepare (the sort's one caller) and the
// list merge it sorts behind (node_clears.hpp's row); the object's static init; the items' key writes in the leaf add
// and in the branch add, each store with the code its value comes from (no address bit in a key). The sort bodies are
// not in: another mod may stand there, and what runs there is probed.
inline constexpr std::array<battle_step::CodeRange, 21> CODE_RANGES = {{
    {.address = 0x3542c35, .length = 0xe7, .hash = 0x16faa90c925eb763},
    {.address = 0x3542d20, .length = 0xdf, .hash = 0x43d6ea464b874857},
    {.address = 0x35462f0, .length = 0x192, .hash = 0x40e4ba1d60ab4191},
    {.address = 0x351ecf0, .length = 0x88, .hash = 0x81fe2d73df61bc76},
    {.address = 0x340d69e, .length = 0x14, .hash = 0xbf56b9a29de5634e},
    {.address = 0x340ece5, .length = 0x14, .hash = 0xa05857548bf7d0e5},
    {.address = 0x340ed95, .length = 0x14, .hash = 0x9117c1f9ab0bdad2},
    {.address = 0x340c9db, .length = 0x14, .hash = 0xd464f0b3dccad6f9},
    node_clears::CODE_RANGES[3],
    {.address = 0x3524ec0, .length = 0xe6, .hash = 0x00dbff838b4994b7},
    {.address = 0x35171b0, .length = 0xc, .hash = 0x051b6e2d44c2943e},
    {.address = 0x3542f10, .length = 0x4a4, .hash = 0x4eeaa44d99438cf3},
    {.address = 0x3543910, .length = 0x2e0, .hash = 0x6b1314be735c8788},
    {.address = 0x35171c0, .length = 0x66, .hash = 0x2ae76a41db05f81c},
    node_clears::CODE_RANGES[6],
    {.address = 0x4d56c0, .length = 0xa7, .hash = 0x9d4e7b7efd9ecad5},
    {.address = 0x340d6eb, .length = 0xe, .hash = 0x30832f8be46e686f},
    {.address = 0x340dc1c, .length = 0xe, .hash = 0x4875c033b860284f},
    {.address = 0x340dca4, .length = 0x19, .hash = 0xf7619946ed6995d5},
    {.address = 0x340ed21, .length = 0xe, .hash = 0x73c8109f2564268f},
    {.address = 0x340f222, .length = 0xcd, .hash = 0xe56b6eddb5cdde83},
}};
static_assert(node_clears::CODE_RANGES[3].address == 0x35170d0 && node_clears::CODE_RANGES[6].address == 0x3524ce0,
              "the two rows taken from node_clears.hpp are the vegetation meshes' reset and merge");
static_assert(std::ranges::all_of(CODE_RANGES, [](const battle_step::CodeRange& range) { return range.length > 0; }));
// The pool's site (sites.h, generated outside SITES) against the table: patcher.hpp's overlap rule looks at SITES only.
static_assert(std::ranges::none_of(SITES, [](const Site& site) {
  return site.address < SITE.address + SITE.length + SITE_MARGIN && site.address + site.length + SITE_MARGIN > SITE.address;
}), "no site of SITES within the pool site's window: one's write would be the other's NEIGHBOUR");
// And no SITES row inside a hashed range: a row that wrote there would turn the pool off at the game's start with one
// "game code differs" line; a change that adds such a site stops here instead.
static_assert(std::ranges::none_of(SITES, [](const Site& site) {
  return std::ranges::any_of(CODE_RANGES, [&site](const battle_step::CodeRange& range) {
    return site.address < range.address + range.length && site.address + site.length > range.address;
  });
}), "no site of SITES inside the pool's hashed code ranges");
// The table slot the entry's thread mode jumps through: the per-thread path.
inline constexpr std::array<battle_step::TableWord, 1> TABLE_WORDS = {{{.address = POOL_TABLE, .value = 0x35462f0}}};
// The object's first word, at the game's start only (the game's static init stores it).
inline constexpr std::array<battle_step::TableWord, 1> OBJECT_WORDS = {{{.address = POOL, .value = POOL_TABLE}}};
// One whole string in the DLL file for every check of the pool (battle_step.hpp CheckCodeRanges: two conversions).
inline constexpr char CODE_LINE[] = "renodx_attila64: vegetation pool: game code differs (%#x+%#x)";

// The loader's way back into the game's entry (0x3542c30), set by the pool's step at init.
static block_pool::WayBack way_back;

// The entry's replacement: the game's own function by a tail call from this function itself (no frame of ours while
// the game's own code runs: every grass call, and every vegetation call the state passes on), else block_pool.hpp's
// kernel for the vegetation object. Not declared noexcept, as hooks.hpp's entries are not: the compiler refuses a
// guaranteed tail call inside a noexcept function's scope.
static ATTILA64_GAME_CALL void* VegetationEntry(void* pool, uint64_t size, uint32_t align_log2) {
  if (block_pool::PassesOn<BLOCK_DATA, POOL>(pool)) {
    [[clang::musttail]] return way_back.original(pool, size, align_log2);
  }
  return block_pool::Allocate<BLOCK_DATA, POOL>(pool, size, align_log2);
}

}  // namespace twattila::attila64_plugin::vegetation_pool
