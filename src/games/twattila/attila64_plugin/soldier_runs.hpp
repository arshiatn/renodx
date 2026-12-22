/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <type_traits>

#include "battle_step.hpp"
#include "loader_api.h"

// Soldier Runs (ROW_SOLDIER_RUNS). The game's drawing thread walks every soldier part of a chunk (at most 69,904) to
// find the few that start a new draw. Here the parallel write task that runs right before marks those parts (heads);
// the game's own loop then walks a list of the heads alone, and the hook at its submit function turns "so many heads"
// back into the number of parts they stand for. Every decision about a draw, its order and its arguments stay the
// game's code. A head too many costs a few nanoseconds; a head missing would draw soldiers with the wrong mesh or
// texture, so a part is a head unless every field either loop looks at is the one of the part before (Follower).
// [OURS: NVIDIA's form for this (Falcor's draw list, one multi-draw call per state) needs draws of one state set to be
// one indirect call, which D3D11 does not have for changing meshes and textures. The marks are the published batch key
// (Haar and Aaltonen, "GPU-Driven Rendering Pipelines", SIGGRAPH 2015: a key of what is not per instance, draws merged
// by it), taken in the last parallel step after the bones page is known.]
namespace twattila::attila64_plugin::soldier_runs {

// The game's code the follower test and the short list stand on, as FNV-1a (64 bits) of its bytes in memory: both draw
// loops whole and the submit function whole, each behind the bytes our hook replaces, and the driver that runs the
// write task and then one loop over the same range. What lies between two ranges is in LOOP_TOPS and SET_PLACES.
inline constexpr uintptr_t COLOUR_LOOP = 0x354ba30;
inline constexpr uintptr_t DEPTH_LOOP = 0x354b670;
inline constexpr uintptr_t MESH_SUBMIT = 0x311c230;
inline constexpr std::array<battle_step::CodeRange, 10> CODE_RANGES = {{
    {.address = COLOUR_LOOP + battle_step::HOOK_BYTES, .length = 0x13b, .hash = 0xfc938f4af732dd2c},
    {.address = 0x354bb78, .length = 0x2b, .hash = 0xf4456fc43a21c70b},
    {.address = 0x354bba5, .length = 0x17b, .hash = 0xa02d60b85d6833f1},
    {.address = 0x354bd28, .length = 0x6b7, .hash = 0x76219280950d0645},
    {.address = DEPTH_LOOP + battle_step::HOOK_BYTES, .length = 0x8b, .hash = 0xb52867e00d8fcb01},
    {.address = 0x354b709, .length = 0x1f, .hash = 0xda997f92aa87fc67},
    {.address = 0x354b72a, .length = 0x157, .hash = 0x1b6c9c6750a34273},
    {.address = 0x354b888, .length = 0x19d, .hash = 0xba8364730fe0eddc},
    {.address = MESH_SUBMIT + battle_step::HOOK_BYTES, .length = 0x293, .hash = 0x08f0fcc48d0e844b},
    {.address = 0x34ee290, .length = 0x50e, .hash = 0x982d12cc3294a8be},
}};
struct CodePlace {
  uint32_t address = 0;
  uint32_t length = 0;
  std::array<uint8_t, 9> bytes = {};  // the game's
};
// Each loop's first instructions per part, where PerfFix puts a prefetch (it reads the list 4 parts ahead): the game's
// bytes, or a jump while his module is loaded.
inline constexpr std::array<CodePlace, 2> LOOP_TOPS = {{
    {.address = 0x354bb70, .length = 8, .bytes = {0x48, 0x8b, 0x84, 0x24, 0xc8, 0x00, 0x00, 0x00}},
    {.address = 0x354b700, .length = 9, .bytes = {0x48, 0x8b, 0x44, 0x24, 0x70, 0x48, 0x8b, 0x40, 0x08}},
}};
inline constexpr uint8_t JUMP_OPCODE = 0xe9;
// Where the game sends a part with shader set 1 or 2 as a draw of its own: per loop the jump and the store that puts
// the set back to 0. The loader's "same shader set" patch overwrites both with nops, and such parts then stay in one
// draw. Any other mix is code nobody read.
inline constexpr std::array<std::array<CodePlace, 2>, 2> SET_PLACES = {{
    {{{.address = 0x354bba3, .length = 2, .bytes = {0x75, 0x1b}},
      {.address = 0x354bd20, .length = 8, .bytes = {0x41, 0xc7, 0x45, 0x20, 0x00, 0x00, 0x00, 0x00}}}},
    {{{.address = 0x354b728, .length = 2, .bytes = {0x75, 0x26}},
      {.address = 0x354b881, .length = 7, .bytes = {0xc7, 0x43, 0x20, 0x00, 0x00, 0x00, 0x00}}}},
}};
inline constexpr uint8_t NOP = 0x90;

// A part (the game's soldier instance) and what the loops compare of it.
inline constexpr size_t PART_MESH = 0x0;            // (0x354bb88, 0x354b70d)
inline constexpr size_t PART_TEXTURES_1 = 0x38;     // (0x354be52)
inline constexpr size_t PART_TEXTURES_2 = 0x40;     // (0x354be7d)
inline constexpr size_t PART_COLOURS = 0x60;        // a colour list or null (0x354beb5)
inline constexpr size_t PART_COLOUR_BANK = 0x68;    // uint32_t (0x354bea7)
inline constexpr size_t PART_BONES_PAGE = 0x6c;     // uint32_t (0x354be3a, 0x354b898)
inline constexpr size_t PART_SHADER_SET = 0x100;    // uint32_t, 0..2 (0x354bd40)
inline constexpr size_t COLOURS_NUMBER = 0x4;       // uint32_t of the colour list; none counts as ~0 (0x354beb9)
// A mesh byte: not 0 = its draws have a largest count and a call for their first part (0x354bb30, 0x354c2c9).
inline constexpr size_t MESH_PART_LIMITED = 0x80;
// The loops' list: its count (only tested for 0) and its part pointers.
inline constexpr size_t LIST_COUNT = 0x4;  // (0x354ba5c, 0x354b690)
inline constexpr size_t LIST_PARTS = 0x8;  // (0x354bb78, 0x354b705)
// The loops' tracker: the parts counted for the running draw, the ring offset of the next draw (raised by the submit
// function by what it draws) and the chunk's part count, at which a loop flushes.
inline constexpr size_t TRACKER_PENDING = 0x90;
inline constexpr size_t TRACKER_START = 0x94;
inline constexpr size_t TRACKER_CHUNK_PARTS = 0x9c;
// The mesh of the part before and its technique, null = its parts are passed over until the mesh changes, also into the
// next chunk (0x354bb99, 0x354bd2f; 0x354b71f, 0x354b88f).
inline constexpr size_t TRACKER_MESH = 0xb0;
inline constexpr size_t TRACKER_TECHNIQUE = 0xb8;
// The game's constant cache switch (1 in the file): with it off each part of a colour draw marks two shader constants
// as changed (0x354c01d, 0x354c070), which a loop over the heads alone would do less often.
inline constexpr uintptr_t CONSTANT_CACHE_ON = 0x4c03258;

inline constexpr uint32_t RUN_MARK_LIMIT = 1u << 17;  // parts of one chunk; the game's ring holds 69,904
inline constexpr uint32_t RUN_HEAD_LIMIT = 16384;
// The heads' last pointer is repeated behind them: a prefetch at the loop's top reads the list 4 parts ahead.
inline constexpr uint32_t RUN_HEAD_PAD = 16;
// Without the test key the first chunks of each start of at least so many parts are checked (Begin), about 20 frames
// of a big battle. [OURS: a wrong follower test raises no fault in play, so nothing else would show it.]
inline constexpr uint32_t START_CHECKS = 64;
inline constexpr uint32_t START_CHECK_PARTS = 2048;

// The running chunk's marks, written by the write task's threads and taken by the drawing thread's loop hook. The
// game's own wait between the two orders them; `covered` carries it (release here, acquire there).
struct RunMarks {
  std::array<std::atomic<uint64_t>, RUN_MARK_LIMIT / 64> heads = {};  // bit = index - base; 1 = could start a new draw
  std::atomic<const void*> list = nullptr;
  std::atomic<uint32_t> base = 0;
  alignas(64) std::atomic<uint32_t> covered = 0;  // the parts whose marks are in
};
static RunMarks marks;

// The loops' list object as they read it, of ours: the heads alone.
struct ShortList {
  uint32_t capacity = 0;
  uint32_t count = 0;
  const uint8_t* const* parts = nullptr;
};
static_assert(offsetof(ShortList, count) == LIST_COUNT && offsetof(ShortList, parts) == LIST_PARTS);

struct CheckTally {
  uint32_t chunks = 0;
  uint64_t parts = 0;
  uint64_t heads = 0;
  uint64_t draws = 0;
};
// `live` and `sets_merge` are set at the first game start, before any part is drawn; `live` goes off for the session at
// a fault. `start`: the running short loop's ring offset (the tracker's), by which the submit hook knows its calls;
// null while none runs. `thread`: the one thread that may play. The rest belongs to that thread alone.
struct State {
  std::atomic<bool> start_pending = false;
  std::atomic<bool> live = false;
  bool sets_merge = false;
  std::atomic<const uint32_t*> start = nullptr;
  std::atomic<uint32_t> thread = 0;
  uint32_t head_count = 0;
  uint32_t cursor = 0;                   // the first head no draw has taken yet
  const void* last_mesh = nullptr;       // of the last draw
  bool fault = false;
  bool checking = false;                 // the game's loop runs with its own list; the submit hook only compares
  uint32_t checks_left = START_CHECKS;
  uint32_t check_parts = START_CHECK_PARTS;  // the smallest chunk that is checked
  CheckTally tally;
  uint64_t played = 0;                   // chunks played with the short list (the tests read it)
  ShortList short_list;
};
static State state;
static std::array<const uint8_t*, RUN_HEAD_LIMIT + RUN_HEAD_PAD> heads = {};
static std::array<uint32_t, RUN_HEAD_LIMIT + 1> positions = {};  // the heads' places in the chunk, then its part count
static_assert(std::is_trivially_destructible_v<State> && std::is_trivially_destructible_v<RunMarks>);

template <typename T>
[[nodiscard]] static T Read(const void* base, size_t offset) noexcept {
  return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(base) + offset);
}

// Whether the game's code in memory is the code the row was written for, and whether parts of one shader set stay in
// one draw (`sets_merge`: only when both loops say so; a head too many is harmless). The first difference is logged.
[[nodiscard]] static bool CheckGameCode(bool perffix_loaded, bool* sets_merge, const LoaderApi& loader) noexcept {
  constexpr const char* DIFFERS = "renodx_attila64: soldier runs: game code differs (%#x+%#x)";
  if (!battle_step::CheckCodeRanges(CODE_RANGES, {}, DIFFERS, loader)) return false;
  const auto holds_the_games = [](const CodePlace& place) {
    return std::memcmp(reinterpret_cast<const void*>(uintptr_t{place.address}), place.bytes.data(), place.length) == 0;
  };
  for (const CodePlace& top : LOOP_TOPS) {
    const bool jumps = *reinterpret_cast<const uint8_t*>(uintptr_t{top.address}) == JUMP_OPCODE;
    if (holds_the_games(top) || (perffix_loaded && jumps)) continue;
    loader.log(DIFFERS, top.address, top.length);
    return false;
  }
  *sets_merge = true;
  for (const auto& loop : SET_PLACES) {
    const bool loop_merges = std::ranges::all_of(loop, [](const CodePlace& place) {
      const auto* code = reinterpret_cast<const uint8_t*>(uintptr_t{place.address});
      return std::all_of(code, code + place.length, [](uint8_t byte) { return byte == NOP; });
    });
    if (!loop_merges && !std::ranges::all_of(loop, holds_the_games)) {
      loader.log(DIFFERS, loop.front().address, loop.front().length);
      return false;
    }
    *sets_merge = *sets_merge && loop_merges;
  }
  return true;
}

// Whether `part`, right behind `before` in its chunk, changes nothing in either loop but the count: every field a
// branch of the colour loop tests (the depth loop tests the mesh and the bones page alone). Nobody writes these fields
// between the write task and the loop.
[[nodiscard]] static bool Follower(const uint8_t* before, const uint8_t* part, bool sets_merge) noexcept {
  const auto colours_number = [](const uint8_t* instance) {
    const auto* colours = Read<const uint8_t*>(instance, PART_COLOURS);
    return (colours == nullptr) ? 0xffffffffu : Read<uint32_t>(colours, COLOURS_NUMBER);
  };
  const auto* mesh = Read<const uint8_t*>(part, PART_MESH);
  const uint32_t set = Read<uint32_t>(part, PART_SHADER_SET);
  return Read<const uint8_t*>(before, PART_MESH) == mesh
         && Read<uint8_t>(mesh, MESH_PART_LIMITED) == 0
         && Read<uint32_t>(before, PART_SHADER_SET) == set
         && (set == 0 || sets_merge)
         && Read<uint32_t>(before, PART_BONES_PAGE) == Read<uint32_t>(part, PART_BONES_PAGE)
         && Read<uint64_t>(before, PART_TEXTURES_1) == Read<uint64_t>(part, PART_TEXTURES_1)
         && Read<uint64_t>(before, PART_TEXTURES_2) == Read<uint64_t>(part, PART_TEXTURES_2)
         && Read<uint32_t>(before, PART_COLOUR_BANK) == Read<uint32_t>(part, PART_COLOUR_BANK)
         && (Read<uint64_t>(before, PART_COLOURS) == Read<uint64_t>(part, PART_COLOURS)
             || colours_number(before) == colours_number(part));
}

// The heads of a write task's range [first, end) of `list`, whose chunk starts at `base`; not empty. Two tasks can
// share a word. A range past the marks' room marks nothing, and the loop hook then finds the chunk not covered.
static void MarkRuns(const void* list, const uint8_t* const* parts, uint32_t first, uint32_t end, uint32_t base) noexcept {
  if (first < base || end - base > RUN_MARK_LIMIT) return;
  const bool sets_merge = state.sets_merge;
  uint64_t bits = 0;
  for (uint32_t index = first; index < end; ++index) {
    const uint32_t place = index - base;
    if (index == base || !Follower(parts[index - 1], parts[index], sets_merge)) {
      bits |= uint64_t{1} << (place % 64);
    }
    if (place % 64 == 63 || index + 1 == end) {
      if (bits != 0) {
        marks.heads[place / 64].fetch_or(bits, std::memory_order_relaxed);
      }
      bits = 0;
    }
  }
  marks.list.store(list, std::memory_order_relaxed);
  marks.base.store(base, std::memory_order_relaxed);
  marks.covered.fetch_add(end - first, std::memory_order_release);
}

// The loop hooks' first half, before the game's loop over [begin, end) of `list`: true = the chunk's heads are in
// state.short_list and the submit hook is armed (End ends it), with state.checking the caller then runs the game's loop
// with its own list, else with the short one; false = the game's loop runs as it was called. Either way no mark is left.
[[nodiscard]] static bool Begin(const void* tracker, const void* list, uint32_t begin, uint32_t end) noexcept {
  const uint32_t covered = marks.covered.exchange(0, std::memory_order_acquire);
  if (covered == 0) return false;
  const uint32_t parts = end - begin;
  const uint32_t thread = GetCurrentThreadId();
  uint32_t player = 0;
  // The loader's patch can be taken back while the game runs (its test setting "flip"), between two frames.
  const auto merges = [](const std::array<CodePlace, 2>& loop) {
    return *reinterpret_cast<const volatile uint8_t*>(uintptr_t{loop.front().address}) == NOP;
  };
  const bool first_player = state.thread.compare_exchange_strong(player, thread, std::memory_order_relaxed);
  if (!state.live.load(std::memory_order_relaxed)
      || (!first_player && player != thread)
      || state.start.load(std::memory_order_relaxed) != nullptr  // inside our own call of a loop
      || covered != parts || parts > RUN_MARK_LIMIT
      || marks.list.load(std::memory_order_relaxed) != list
      || marks.base.load(std::memory_order_relaxed) != begin
      || Read<uint32_t>(tracker, TRACKER_PENDING) != 0
      || Read<uint32_t>(tracker, TRACKER_CHUNK_PARTS) < parts
      // the first parts are passed over although their mesh can have a technique by now and be drawn further on: the
      // submit hook would take those heads for the drawn ones
      || (Read<const void*>(tracker, TRACKER_TECHNIQUE) == nullptr
          && Read<const void*>(tracker, TRACKER_MESH)
                 == Read<const void*>(Read<const uint8_t* const*>(list, LIST_PARTS)[begin], PART_MESH))
      || *reinterpret_cast<const volatile uint8_t*>(CONSTANT_CACHE_ON) == 0
      || (state.sets_merge && !std::ranges::all_of(SET_PLACES, merges))) {
    for (std::atomic<uint64_t>& word : marks.heads) {
      word.store(0, std::memory_order_relaxed);
    }
    return false;
  }

  // A chunk whose parts are mostly heads is not worth the detour: counted first, its words are only set back.
  const std::span<std::atomic<uint64_t>> words(marks.heads.data(), (parts + 63) / 64);
  uint32_t marked = 0;
  for (const std::atomic<uint64_t>& word : words) {
    marked += std::popcount(word.load(std::memory_order_relaxed));
  }
  if (marked > std::min(RUN_HEAD_LIMIT, parts / 2)) {
    for (std::atomic<uint64_t>& word : words) {
      word.store(0, std::memory_order_relaxed);
    }
    return false;
  }
  const auto* const* chunk = Read<const uint8_t* const*>(list, LIST_PARTS) + begin;
  uint32_t head_count = 0;
  for (uint32_t word = 0; word < words.size(); ++word) {
    uint64_t bits = words[word].load(std::memory_order_relaxed);
    if (bits == 0) continue;
    words[word].store(0, std::memory_order_relaxed);
    for (; bits != 0; bits &= bits - 1) {
      const uint32_t place = (word * 64) + std::countr_zero(bits);
      heads[head_count] = chunk[place];
      positions[head_count] = place;
      ++head_count;
    }
  }
  positions[head_count] = parts;
  std::fill_n(heads.begin() + head_count, RUN_HEAD_PAD, heads[head_count - 1]);
  state.short_list = {.capacity = head_count, .count = head_count, .parts = heads.data()};
  state.head_count = head_count;
  state.cursor = 0;
  state.last_mesh = nullptr;
  state.fault = false;
  state.checking = state.checks_left != 0 && parts >= state.check_parts;
  state.start.store(reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(tracker) + TRACKER_START),
                    std::memory_order_relaxed);
  return true;
}

// The submit hook's part, for a draw of `count` heads (not 0) of `mesh` while Begin's loop runs: how many parts they
// stand for. The loop passes over the parts of a mesh without a technique uncounted, so their heads are stepped over. In
// a check the count is already in parts and comes back as it is; it must be the next heads' runs exactly.
[[nodiscard]] static uint32_t ExpandRuns(const void* mesh, uint32_t count) noexcept {
  const auto is_next = [mesh] {
    return state.cursor < state.head_count && Read<const void*>(heads[state.cursor], PART_MESH) == mesh;
  };
  while (state.cursor < state.head_count && !is_next()) {
    ++state.cursor;
  }
  state.last_mesh = mesh;
  if (state.checking) {
    ++state.tally.draws;
    uint32_t parts = 0;
    for (; parts < count && is_next(); ++state.cursor) {
      parts += positions[state.cursor + 1] - positions[state.cursor];
    }
    state.fault = state.fault || parts != count;
    return count;
  }
  if (count > state.head_count - state.cursor) {
    state.fault = true;
    return count;
  }
  const uint32_t parts = positions[state.cursor + count] - positions[state.cursor];
  state.cursor += count;
  return parts;
}

// The loop hooks' second half, behind the game's loop: heads left over must be of meshes no draw came for. A fault ends
// the row for the session: a checked chunk was still drawn by the game's own loop, the one a fault in play was found in
// was not.
static void End(const LoaderApi& loader) noexcept {
  state.start.store(nullptr, std::memory_order_relaxed);
  for (uint32_t head = state.cursor; head < state.head_count && state.last_mesh != nullptr; ++head) {
    state.fault = state.fault || Read<const void*>(heads[head], PART_MESH) == state.last_mesh;
  }
  if (state.fault) {
    state.live.store(false, std::memory_order_relaxed);
  }
  if (state.checking) {
    CheckTally* tally = &state.tally;
    ++tally->chunks;
    tally->parts += positions[state.head_count];
    tally->heads += state.head_count;
    --state.checks_left;
    // A check over a whole battle (the test key) says how far it is now and then.
    if (state.fault || state.checks_left == 0 || (tally->chunks >= START_CHECKS && std::has_single_bit(tally->chunks))) {
      loader.log("renodx_attila64: soldier runs: check: %u chunks, %llu parts, %llu heads, %llu draws, %u differ%s",
                 tally->chunks, tally->parts, tally->heads, tally->draws, (state.fault ? 1u : 0u),
                 (state.fault ? ", the game's loops run" : ""));
    }
    return;
  }
  ++state.played;
  if (state.fault) {
    loader.log("renodx_attila64: soldier runs: a draw did not match its heads, the game's loops run");
  }
}

}  // namespace twattila::attila64_plugin::soldier_runs
