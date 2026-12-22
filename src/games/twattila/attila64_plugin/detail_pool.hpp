/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "battle_step.hpp"
#include "block_pool.hpp"
#include "loader_api.h"
#include "rigid_pool.hpp"
#include "sites.h"
#include "trampoline.hpp"

// The detail pools: the game's allocators of the draw items of ground dirt decals (the decal-dirt list, the object at
// decal_dirt::POOL, entry 0x3547020) and of far-away flat models (the billboard list, billboard::POOL, entry
// 0x3541130). Each object has its own entry, block size and hook; each entry's replacement runs block_pool.hpp's
// kernel for its one object (what the kernel does, what the game sees, prior art: there) and passes every other
// object on. Both stand behind one value key (plugin_block.h INI_DETAIL_POOL), each with a step, lines and a
// game-start probe of its own, so one can be out while the other is in.
// Every call of the game's own path reads the mode byte, which lies on the cache line of the object's lock, and the
// slot words beside it; ours takes no lock of the game's and stores `current` once per block_pool::BLOCKS_PER_TAKE
// blocks.
// Nothing orders or hashes item addresses. The decal-dirt list's sort compares the uint64_t key at +0x50, the
// billboard list's the uint32_t at +0 (unsigned), both through the list's item pointers; no key holds address bits
// (the key writes are held below); the lists' other readers are the renderer's draw lists. The sort that runs, the
// game's or another one at the same entries or call site, is probed at every game start with the same records at two
// address layouts, and the bytes the first start's probe ran through are compared at every later start (main.cpp):
// a list whose probe or compare fails stays the game's.
namespace twattila::attila64_plugin::detail_pool {

// What every held range of a detail pool must keep clear of, as rigid_pool.hpp asserts it for its own: no empty
// range; none that reaches into the list's sort window (a known rewrite of the window must not turn the pool off);
// no row of SITES inside one (a row that wrote there would turn the pool off at the game's start with one "game code
// differs" line), and none within the pool site's own window (one's write would be the other's NEIGHBOUR:
// patcher.hpp's overlap rule looks at SITES only, and a pool's site is generated outside it).
[[nodiscard]] consteval bool RangesStandClear(std::span<const battle_step::CodeRange> ranges, const Site& pool_site,
                                              uint32_t sort_window) {
  return std::ranges::all_of(ranges, [sort_window](const battle_step::CodeRange& range) {
           return range.length > 0
                  && (range.address >= sort_window + rigid_pool::SORT_WINDOW_BYTES
                      || range.address + range.length <= sort_window);
         })
         && std::ranges::none_of(SITES, [&ranges, &pool_site](const Site& site) {
              return (site.address < pool_site.address + pool_site.length + SITE_MARGIN
                      && site.address + site.length + SITE_MARGIN > pool_site.address)
                     || std::ranges::any_of(ranges, [&site](const battle_step::CodeRange& range) {
                          return site.address < range.address + range.length && site.address + site.length > range.address;
                        });
            });
}

namespace decal_dirt {

// The game's block for this pool (block_pool.hpp: the block's layout from this one number).
inline constexpr uint32_t BLOCK_DATA = 0xff0;
inline constexpr uintptr_t POOL = 0x526fdd8;
// The object's first word once the game's static init has run: its table, whose first slot is the per-thread path
// (0x35471f0).
inline constexpr uint32_t POOL_TABLE = 0x3c80f20;
// The list's sort as its one prepare calls it: `call LIST_SORT; mov rdi, rbx; mov rsi, r15; call LIST_SORT_FINISH`,
// rigid_pool::SORT_WINDOW_BYTES bytes at SORT_WINDOW. This plugin's own list sort may rewrite the window
// (list_sort.hpp; rigid_pool::REWRITTEN_SORT_HEAD, then one function's address), and that function falls back to the
// window's two game functions: the game-start probe reads the window and probes the two-part sort, and the
// rewrite's function too when there is one. PerfFix's own rewrite (PERFFIX_SORT_TAIL) is read the same way. Any other
// bytes leave the list the game's.
inline constexpr uintptr_t LIST_SORT = 0x3527230;
inline constexpr uintptr_t LIST_SORT_FINISH = 0x3527580;
inline constexpr uint32_t SORT_WINDOW = 0x35142dd;
// What stands behind the first call of the window while PerfFix sorts this list: that call goes to his one function,
// with the game's three arguments, the game's two register moves stay, and a five-byte nop stands where the call of
// LIST_SORT_FINISH was. So one call sorts the whole list, as with our rewrite. The form was worked out from the
// fingerprint of the window in our own logs (list_sort.hpp OtherSortAt's line; soldier_pool_test.cpp holds the check),
// not from his files. It is only read while his module is loaded, and what the call runs is probed.
inline constexpr std::array<uint8_t, rigid_pool::SORT_WINDOW_BYTES - trampoline::JUMP_BYTES> PERFFIX_SORT_TAIL = {
    0x48, 0x89, 0xdf, 0x4c, 0x89, 0xfe, 0x0f, 0x1f, 0x44, 0x00, 0x00};
// The game-start probe's records are the rigid list's (rigid_pool::RIGID_PROBE_KEY, RIGID_PROBE_SERIAL): the same
// uint64_t key at +0x50, and no sort that can run here reads +0x60: neither the game's, nor ours, nor PerfFix 7.7.1's,
// the one version of his that is asked (main.cpp detail_pool_start). An item is 0xf0 bytes (the add sites' size).
static_assert(block_pool::PROBE_RECORD_STRIDE >= 0xf0);

// The game code all of the above is read from, as FNV-1a (64 bits) of its bytes in memory. In order: the entry after
// the bytes the hook replaces, the unlocked block path, the per-thread path and the block free; the four add sites
// (object, size, alignment, the call; two of them with one store of a float before the call); behind the first add
// site of each of the two add functions, the code from the call's return to the item's two key stores (every store
// with the code its value comes from); the two item constructors the second add sites call (they build the key); the
// list's setup and its teardown with its rebuild (the mode inputs change only there), the list's free, the per-frame
// reset and the list merge; the list's prepare in the two parts around its sort window (the window's bytes are not
// held: the probe reads them); the object's two static inits. No address bit in a key. The sort bodies are not in:
// another mod may stand there, and what runs there is probed.
inline constexpr std::array<battle_step::CodeRange, 21> CODE_RANGES = {{
    {.address = 0x3547025, .length = 0xe7, .hash = 0x5dad0b2a4507289f},
    {.address = 0x3547110, .length = 0xdf, .hash = 0x695d0157c65956cf},
    {.address = 0x35471f0, .length = 0x192, .hash = 0xfe100b805a68bc16},
    {.address = 0x351ec60, .length = 0x88, .hash = 0x373203fb88cae54a},
    {.address = 0x340a41c, .length = 0x14, .hash = 0x610e1cbf0465d1ec},
    {.address = 0x340a944, .length = 0x1a, .hash = 0xcda9ddda4649602c},
    {.address = 0x340b04c, .length = 0x14, .hash = 0x9e4be14368a1e040},
    {.address = 0x340b5dc, .length = 0x1a, .hash = 0x34931ab0ed8f9e04},
    {.address = 0x340a430, .length = 0x150, .hash = 0xa65fd4ca1c1561b6},
    {.address = 0x340b060, .length = 0x16d, .hash = 0x0cd59dc02464c894},
    {.address = 0x34f1810, .length = 0x1a3, .hash = 0xc996c74fff0f2fcd},
    {.address = 0x34f1b40, .length = 0x1b3, .hash = 0x39eeb2c50a5fc0c7},
    {.address = 0x3547390, .length = 0x2e0, .hash = 0x4e216bf2a9e77c47},
    {.address = 0x3547670, .length = 0x4a4, .hash = 0x0cd39a6dd52203ce},
    {.address = 0x35278f0, .length = 0xe6, .hash = 0x930849035f78e179},
    {.address = 0x35141a0, .length = 0xd7, .hash = 0x8fba3866d7aefd54},
    {.address = 0x3527710, .length = 0x1e0, .hash = 0xb91caf13a21b6b76},
    {.address = 0x3514290, .length = 0x4d, .hash = 0x793e86b3d532109d},
    {.address = 0x35142ed, .length = 0x9, .hash = 0x5f578bb76a2714dd},
    {.address = 0x4d5500, .length = 0x1f, .hash = 0x57dbd78bd517bbd3},
    {.address = 0x4d5520, .length = 0xa7, .hash = 0x3d0db572cdcaf654},
}};
static_assert(RangesStandClear(CODE_RANGES, SITE, SORT_WINDOW),
              "the decal-dirt pool's ranges: none empty, none in the sort window, no site of SITES in one or within the "
              "pool site's window");
// The table slot the entry's thread mode jumps through: the per-thread path.
inline constexpr std::array<battle_step::TableWord, 1> TABLE_WORDS = {{{.address = POOL_TABLE, .value = 0x35471f0}}};
// The object's first word, at the game's start only (the game's static init stores it).
inline constexpr std::array<battle_step::TableWord, 1> OBJECT_WORDS = {{{.address = POOL, .value = POOL_TABLE}}};
// One whole string in the DLL file for every check of the pool (battle_step.hpp CheckCodeRanges: two conversions).
inline constexpr char CODE_LINE[] = "renodx_attila64: decal-dirt pool: game code differs (%#x+%#x)";

// The loader's way back into the game's entry (0x3547020), set by the pool's step at init.
static block_pool::WayBack way_back;

}  // namespace decal_dirt

namespace billboard {

// The game's block for this pool (block_pool.hpp: the block's layout from this one number).
inline constexpr uint32_t BLOCK_DATA = 0xfd0;
inline constexpr uintptr_t POOL = 0x526ffa0;
// The object's first word once the game's static init has run: its table, whose first slot is the per-thread path
// (0x3541ef0).
inline constexpr uint32_t POOL_TABLE = 0x3c80510;
// The list's sort as its one prepare calls it, the decal-dirt list's form at SORT_WINDOW: ascending by the
// uint32_t at +0, unsigned. No rewrite of this window is known: any bytes but the game's two calls leave the list
// the game's.
inline constexpr uintptr_t LIST_SORT = 0x35229d0;
inline constexpr uintptr_t LIST_SORT_FINISH = 0x3522d20;
inline constexpr uint32_t SORT_WINDOW = 0x351890d;
// The game-start probe's records: a billboard item (0x58 bytes, the add site's size) with its key; the serial number
// lies where the sort does not read.
inline constexpr size_t PROBE_KEY = 0x0;      // a uint32_t
inline constexpr size_t PROBE_SERIAL = 0x50;  // a uint32_t
static_assert(block_pool::PROBE_RECORD_STRIDE >= 0x58);

// The game code all of the above is read from, as FNV-1a (64 bits) of its bytes in memory. In order: the entry after
// the bytes the hook replaces, the unlocked block path, the per-thread path and the block free; the one add site
// (object, size, alignment, the call) and, behind it, the code from the call's return to the item's key store (the
// store with the code its value comes from; no address bit in the key); the list's setup and its teardown with its
// rebuild (the mode inputs change only there), the list's free, the per-frame reset and the list merge; the list's
// prepare in the two parts around its sort window (the window's bytes are not held: the probe reads them); the
// object's two static inits. The sort bodies are not in: what runs there is probed.
inline constexpr std::array<battle_step::CodeRange, 15> CODE_RANGES = {{
    {.address = 0x3541135, .length = 0xe7, .hash = 0x166d7d7064878cf4},
    {.address = 0x3541220, .length = 0xdf, .hash = 0xa99b6645d243d467},
    {.address = 0x3541ef0, .length = 0x192, .hash = 0xf1e193aad42490bd},
    {.address = 0x351ed80, .length = 0x88, .hash = 0x50c265c0dfb7ae02},
    {.address = 0x340fe62, .length = 0x14, .hash = 0x395aadecdb34c26f},
    {.address = 0x340fe76, .length = 0x57, .hash = 0xe12c046553a220ea},
    {.address = 0x3542090, .length = 0x2e0, .hash = 0x852e394860c7ec55},
    {.address = 0x3541410, .length = 0x4a4, .hash = 0xfc499b9515031ec2},
    {.address = 0x3523080, .length = 0xe6, .hash = 0x95f5cd838d5837b2},
    {.address = 0x35187d0, .length = 0xd7, .hash = 0x9c72c14a5442c223},
    {.address = 0x3522ea0, .length = 0x1e0, .hash = 0xf15eeccd16443954},
    {.address = 0x35188c0, .length = 0x4d, .hash = 0x935b589a08a01eb3},
    {.address = 0x351891d, .length = 0x9, .hash = 0x5f578bb76a2714dd},
    {.address = 0x4d5770, .length = 0x1f, .hash = 0x22ccf377213f12cb},
    {.address = 0x4d5790, .length = 0xa7, .hash = 0x71516649ec658741},
}};
static_assert(RangesStandClear(CODE_RANGES, SITE, SORT_WINDOW),
              "the billboard pool's ranges: none empty, none in the sort window, no site of SITES in one or within the "
              "pool site's window");
// The table slot the entry's thread mode jumps through: the per-thread path.
inline constexpr std::array<battle_step::TableWord, 1> TABLE_WORDS = {{{.address = POOL_TABLE, .value = 0x3541ef0}}};
// The object's first word, at the game's start only (the game's static init stores it).
inline constexpr std::array<battle_step::TableWord, 1> OBJECT_WORDS = {{{.address = POOL, .value = POOL_TABLE}}};
// One whole string in the DLL file for every check of the pool (battle_step.hpp CheckCodeRanges: two conversions).
inline constexpr char CODE_LINE[] = "renodx_attila64: billboard pool: game code differs (%#x+%#x)";

// The loader's way back into the game's entry (0x3541130), set by the pool's step at init.
static block_pool::WayBack way_back;

}  // namespace billboard

// Each entry's replacement: the game's own function by a tail call from this function itself (no frame of ours while
// the game's own code runs: another object, and every call the state passes on), else block_pool.hpp's kernel for
// the entry's object. Not declared noexcept, as hooks.hpp's entries are not: the compiler refuses a guaranteed tail
// call inside a noexcept function's scope.
static ATTILA64_GAME_CALL void* DecalDirtPoolEntry(void* pool, uint64_t size, uint32_t align_log2) {
  if (block_pool::PassesOn<decal_dirt::BLOCK_DATA, decal_dirt::POOL>(pool)) {
    [[clang::musttail]] return decal_dirt::way_back.original(pool, size, align_log2);
  }
  return block_pool::Allocate<decal_dirt::BLOCK_DATA, decal_dirt::POOL>(pool, size, align_log2);
}
static ATTILA64_GAME_CALL void* BillboardPoolEntry(void* pool, uint64_t size, uint32_t align_log2) {
  if (block_pool::PassesOn<billboard::BLOCK_DATA, billboard::POOL>(pool)) {
    [[clang::musttail]] return billboard::way_back.original(pool, size, align_log2);
  }
  return block_pool::Allocate<billboard::BLOCK_DATA, billboard::POOL>(pool, size, align_log2);
}

}  // namespace twattila::attila64_plugin::detail_pool
