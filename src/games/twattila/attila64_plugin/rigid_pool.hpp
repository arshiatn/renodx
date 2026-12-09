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

// The scenery pool: the game's allocator of the draw items of buildings, props and other rigid models (the rigid
// list, the object at RIGID_POOL) and of ground decals (the decal list, DECAL_POOL). Both objects go through one
// entry (0x33937a0) and share one block size; RigidPoolEntry replaces the entry and runs block_pool.hpp's kernel for
// each of the two, every object with its own state (what the kernel does, what the game sees, prior art: there).
// Every call of the game's own path reads the mode byte and the index object on the cache line of the chain's
// `current` word, which every take of a block writes, and the slot table's pointer beside the lock; ours stores
// `current` once per block_pool::BLOCKS_PER_TAKE blocks and takes no lock of the game's.
// Nothing orders or hashes item addresses. The rigid list's sort compares the uint64_t key at +0x50, the decal
// list's the dword at +0x40 and then the float at +0x3c, both through the list's item pointers; no key holds address
// bits (the key writes are held below); the lists' other readers are the renderer's draw lists. The sort that runs,
// the game's or another one at the same entries or call sites, is probed at every game start with the same records
// at two address layouts (main.cpp), each list on its own: a list whose probe fails stays the game's.
namespace twattila::attila64_plugin::rigid_pool {

// The game's block for this pool (block_pool.hpp: the block's layout from this one number).
inline constexpr uint32_t BLOCK_DATA = 0xfa0;
inline constexpr uintptr_t RIGID_POOL = 0x525be78;
inline constexpr uintptr_t DECAL_POOL = 0x5270200;
// Each object's first word once the game's static init has run: the pool's table, whose first slot is the
// per-thread path (0x31aa610).
inline constexpr uint32_t POOL_TABLE = 0x3c1c4e0;

// The rigid list's sort as the game's four prepares call it: `call RIGID_SORT; mov rdi, r; mov rsi, r; call
// RIGID_SORT_FINISH`, 16 bytes at each of RIGID_SORT_WINDOWS (the main prepare, debug geometry, the river, the
// campaign tree). A rewrite of such a window that this plugin knows is REWRITTEN_SORT_HEAD and then the address of
// one function (first, last) that sorts the whole list: `call [rip + 2]; jmp +8; <address>`. The game-start probe
// reads each window and probes what it calls; any other bytes leave the rigid list the game's.
inline constexpr uintptr_t RIGID_SORT = 0x3392d90;
inline constexpr uintptr_t RIGID_SORT_FINISH = 0x33931a0;
inline constexpr std::array<uint32_t, 4> RIGID_SORT_WINDOWS = {0x351233d, 0x32a97f6, 0x32ac9dd, 0x341f0ed};
inline constexpr size_t SORT_WINDOW_BYTES = 16;
inline constexpr std::array<uint8_t, 8> REWRITTEN_SORT_HEAD = {0xff, 0x15, 0x02, 0x00, 0x00, 0x00, 0xeb, 0x08};
// The decal list's sort, as its one prepare calls it (0x3461346 / 0x3461351): descending by the dword, then
// ascending by the float.
inline constexpr uintptr_t DECAL_SORT = 0x3538730;
inline constexpr uintptr_t DECAL_SORT_FINISH = 0x3538830;

// The game-start probes' records: a rigid item (0xc8 bytes, the add sites' size) with its key, a decal item (0xa0
// bytes) with its two; the serial number lies where neither sort reads.
inline constexpr size_t RIGID_PROBE_KEY = 0x50;     // a uint64_t
inline constexpr size_t RIGID_PROBE_SERIAL = 0x60;  // a uint32_t
inline constexpr size_t DECAL_PROBE_KEY = 0x40;     // an int32_t, compared first
inline constexpr size_t DECAL_PROBE_DEPTH = 0x3c;   // a float
inline constexpr size_t DECAL_PROBE_SERIAL = 0x48;  // a uint32_t
static_assert(block_pool::PROBE_RECORD_STRIDE >= 0xc8);

// The game code all of the above is read from, as FNV-1a (64 bits) of its bytes in memory. In order: the entry after
// the bytes the hook replaces, the unlocked block path, the per-thread path and the block free; the 14 add sites
// (object, size, alignment: 13 of the rigid list, the decal list's last), each exactly its 20 bytes; the four
// per-frame resets (the generic rigid one is node_clears.hpp's own row, then the river's, the campaign tree's, the
// decal list's); the rigid list's free and the two stubs that are its only ways in; the rigid and the decal list's
// setup and teardown with its rebuild (the mode inputs change only there); the two list merges (the rigid one
// node_clears.hpp's row); the four rigid prepares, each in the two parts around its sort window (RIGID_SORT_WINDOWS:
// the window's 16 bytes are not held, the probe reads them); the decal prepare; the objects' four static inits; the
// rigid items' 12 key writes, each store with the code its value comes from, the river key's builder, and the decal
// item's two key writes (no address bit in a key). The sort bodies are not in: another mod may stand there, and what
// runs there is probed.
inline constexpr std::array<battle_step::CodeRange, 58> CODE_RANGES = {{
    {.address = 0x33937a5, .length = 0xe7, .hash = 0xfdbcc1c398d65f18},
    {.address = 0x3393890, .length = 0xdf, .hash = 0xc23dc556886e838a},
    {.address = 0x31aa610, .length = 0x192, .hash = 0xfb9e648a873edbdd},
    {.address = 0x317dce0, .length = 0x88, .hash = 0x28cbf228d842eeb1},
    {.address = 0x32ac7c8, .length = 0x14, .hash = 0xd2b3828c020587a7},
    {.address = 0x3406d96, .length = 0x14, .hash = 0x2f0e361ebc0d62a4},
    {.address = 0x34072fa, .length = 0x14, .hash = 0xcab215dd1d6a4467},
    {.address = 0x3407fd1, .length = 0x14, .hash = 0xef9b7db2ee34638b},
    {.address = 0x3408739, .length = 0x14, .hash = 0x148f26267e98fe0a},
    {.address = 0x3408f41, .length = 0x14, .hash = 0x869b5e6a93b074aa},
    {.address = 0x340943a, .length = 0x14, .hash = 0x9dde3723582c5936},
    {.address = 0x3409980, .length = 0x14, .hash = 0x20b830614f81679f},
    {.address = 0x3409e5f, .length = 0x14, .hash = 0x31d99070242d3ca3},
    {.address = 0x340bd2c, .length = 0x14, .hash = 0x3e59af9f5edf6caf},
    {.address = 0x340c229, .length = 0x14, .hash = 0xeb24e2bc3b795d49},
    {.address = 0x341f3c5, .length = 0x14, .hash = 0x6babf3a44c133fe8},
    {.address = 0x3511fc2, .length = 0x14, .hash = 0xb5e74f38b7d79e7a},
    {.address = 0x3461838, .length = 0x14, .hash = 0xe23c4a5736c30025},
    node_clears::CODE_RANGES[2],
    {.address = 0x32acad0, .length = 0xd7, .hash = 0x71c106a4672a61f4},
    {.address = 0x341f1c0, .length = 0xd7, .hash = 0x90f00fbb75a21bd1},
    {.address = 0x3461430, .length = 0xd7, .hash = 0x580e14c1efc6d272},
    {.address = 0x34f44f0, .length = 0xe6, .hash = 0x8f5e7c7d89f1fee1},
    {.address = 0x35122e0, .length = 0xc, .hash = 0x115f1c2b08310264},
    {.address = 0x341f2a0, .length = 0xc, .hash = 0xb4ceba5ff9df753c},
    {.address = 0x3336de0, .length = 0x2e0, .hash = 0xe04a3fb555c654a6},
    {.address = 0x33370c0, .length = 0x4a4, .hash = 0xcd350a7cffe11825},
    {.address = 0x34f86d0, .length = 0x2e0, .hash = 0xbc2af4a7b3ea91d2},
    {.address = 0x34f89b0, .length = 0x4a4, .hash = 0xece70d03f90975d1},
    node_clears::CODE_RANGES[5],
    {.address = 0x3537130, .length = 0x1e0, .hash = 0xd1eb9c6d47363959},
    {.address = 0x35122f0, .length = 0x4d, .hash = 0x4f6b4339b3804ce3},
    {.address = 0x351234d, .length = 0x9, .hash = 0x5f578bb76a2714dd},
    {.address = 0x32a97b0, .length = 0x46, .hash = 0xf74d05298bb56355},
    {.address = 0x32a9806, .length = 0xa, .hash = 0xd25f1a767dd10e02},
    {.address = 0x32ac990, .length = 0x4d, .hash = 0x8a1d767a73e9b360},
    {.address = 0x32ac9ed, .length = 0x9, .hash = 0x5f578bb76a2714dd},
    {.address = 0x341f0a0, .length = 0x4d, .hash = 0x477e11b9b9be6103},
    {.address = 0x341f0fd, .length = 0x9, .hash = 0x5f578bb76a2714dd},
    {.address = 0x3461300, .length = 0x60, .hash = 0xd1d4602a7cde2665},
    {.address = 0x4c7900, .length = 0xa7, .hash = 0xd3759e647ba24f7a},
    {.address = 0x4cd9a0, .length = 0xa7, .hash = 0xa710cf71c9305120},
    {.address = 0x4d5340, .length = 0xa7, .hash = 0xf5b047ceace6078e},
    {.address = 0x4d5af0, .length = 0xa7, .hash = 0xe04a6dbee72ddd75},
    {.address = 0x3406dd3, .length = 0x107, .hash = 0x3ea4c397e35e7653},
    {.address = 0x3407343, .length = 0xe0, .hash = 0x808d7cdfc50a9b31},
    {.address = 0x3407ff5, .length = 0xda, .hash = 0x627063ce00205f2d},
    {.address = 0x3408758, .length = 0xcb, .hash = 0x35e9cf15a52d208d},
    {.address = 0x3408f7e, .length = 0xef, .hash = 0xb24482ca2a493494},
    {.address = 0x3409483, .length = 0xe0, .hash = 0x808d7cdfc50a9b31},
    {.address = 0x34099bc, .length = 0xa3, .hash = 0x0fda4f806c8d6a9d},
    {.address = 0x3409ea7, .length = 0xff, .hash = 0x6731d266e76017fc},
    {.address = 0x340bd68, .length = 0xc0, .hash = 0x9d9f5bf7805df487},
    {.address = 0x340c271, .length = 0x11d, .hash = 0xfba8a80d97531cf8},
    {.address = 0x341f3b5, .length = 0xf3, .hash = 0x22656861379d5344},
    {.address = 0x3511fe1, .length = 0xda, .hash = 0x0291453d327ab4c5},
    {.address = 0x33f5760, .length = 0x8b, .hash = 0x14f822d89aa41b85},
    {.address = 0x34618c8, .length = 0x17, .hash = 0xf8cb5419cf59ba53},
}};
static_assert(node_clears::CODE_RANGES[2].address == 0x3512200 && node_clears::CODE_RANGES[5].address == 0x338f690,
              "the two rows taken from node_clears.hpp are the rigid meshes' reset and merge");
static_assert(std::ranges::all_of(CODE_RANGES, [](const battle_step::CodeRange& range) { return range.length > 0; }));
// No held range reaches into a sort window: a known rewrite of the window must not turn the pool off.
static_assert(std::ranges::none_of(CODE_RANGES, [](const battle_step::CodeRange& range) {
  return std::ranges::any_of(RIGID_SORT_WINDOWS, [&range](uint32_t window) {
    return range.address < window + SORT_WINDOW_BYTES && range.address + range.length > window;
  });
}), "no code range overlaps a rigid sort window");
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
inline constexpr std::array<battle_step::TableWord, 1> TABLE_WORDS = {{{.address = POOL_TABLE, .value = 0x31aa610}}};
// Each object's first word, at the game's start only (the game's static init stores it).
inline constexpr std::array<battle_step::TableWord, 2> OBJECT_WORDS = {{
    {.address = RIGID_POOL, .value = POOL_TABLE},
    {.address = DECAL_POOL, .value = POOL_TABLE},
}};
// One whole string in the DLL file for every check of the pool (battle_step.hpp CheckCodeRanges: two conversions).
inline constexpr char CODE_LINE[] = "renodx_attila64: scenery pool: game code differs (%#x+%#x)";

// The loader's way back into the game's entry (0x33937a0), set by the pool's step at init.
static block_pool::WayBack way_back;

// The entry's replacement: by the object, the rigid list's state or the decal list's, each block_pool.hpp's kernel;
// every other object, and every call a state passes on, is the game's own function by a tail call from this function
// itself (no frame of ours while the game's own code runs). Not declared noexcept, as hooks.hpp's entries are not:
// the compiler refuses a guaranteed tail call inside a noexcept function's scope.
static ATTILA64_GAME_CALL void* RigidPoolEntry(void* pool, uint64_t size, uint32_t align_log2) {
  if (reinterpret_cast<uintptr_t>(pool) == RIGID_POOL) {
    if (block_pool::PassesOn<BLOCK_DATA, RIGID_POOL>(pool)) {
      [[clang::musttail]] return way_back.original(pool, size, align_log2);
    }
    return block_pool::Allocate<BLOCK_DATA, RIGID_POOL>(pool, size, align_log2);
  }
  // Every object but the decal list's passes on here too.
  if (block_pool::PassesOn<BLOCK_DATA, DECAL_POOL>(pool)) {
    [[clang::musttail]] return way_back.original(pool, size, align_log2);
  }
  return block_pool::Allocate<BLOCK_DATA, DECAL_POOL>(pool, size, align_log2);
}

}  // namespace twattila::attila64_plugin::rigid_pool
