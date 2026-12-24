/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <emmintrin.h>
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
#include <utility>

#include "battle_step.hpp"
#include "loader_api.h"
#include "patcher.hpp"
#include "sites.h"

// Soldier Runs (ROW_SOLDIER_RUNS). The game's drawing thread walks every soldier part of a chunk (at most 69,904) to
// find the few that start a new draw. Here the parallel write task that runs right before marks those parts (heads); a
// copy of the game's own loop, made in memory at the game's start, then walks a list of the heads alone, and its draws
// go through CountedSubmit (hooks.hpp), which turns "so many heads" back into the number of parts they stand for. Every
// decision about a draw, its order and its arguments stay the game's code but for the records of passed-over parts
// (ExpandRuns), and the game's loops and its submit function stay as they are for every chunk the row does not play. A
// head too many costs a few nanoseconds; a head missing would draw soldiers with the wrong mesh or texture, so a part is
// a head unless every field either loop looks at, in the code whose bytes are checked below, is the one of the part
// before (Follower).
// [OURS: NVIDIA's form for this (Falcor's draw list, one multi-draw call per state) needs draws of one state set to be
// one indirect call, which D3D11 does not have for changing meshes and textures. The marks are the published batch key
// (Haar and Aaltonen, "GPU-Driven Rendering Pipelines", SIGGRAPH 2015: a key of what is not per instance, draws merged
// by it), taken in the last parallel step after the bones page is known.]
namespace twattila::attila64_plugin::soldier_runs {

// The game's code the follower test and the copies stand on, as FNV-1a (64 bits) of its bytes in memory: both draw loops
// whole behind the bytes our hook replaces, the submit function whole, and the driver that runs the write task and then
// one loop over the same range. What lies between two ranges is in LOOP_TOPS and SET_PLACES.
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
    {.address = MESH_SUBMIT, .length = 0x298, .hash = 0x957e0b5c5e553809},
    {.address = 0x34ee290, .length = 0x50e, .hash = 0x982d12cc3294a8be},
}};
struct CodePlace {
  uint32_t address = 0;
  uint32_t length = 0;
  std::array<uint8_t, 9> bytes = {};  // the game's
};
enum Loop : uint8_t { LOOP_COLOUR,
                      LOOP_DEPTH,
                      LOOP_COUNT };
// Each loop's first instructions per part, where PerfFix puts a prefetch: the game's bytes, or, while his module is
// loaded, a jump to code that prefetches and runs these same bytes, in either order, and jumps back right behind them.
inline constexpr std::array<CodePlace, LOOP_COUNT> LOOP_TOPS = {{
    {.address = 0x354bb70, .length = 8, .bytes = {0x48, 0x8b, 0x84, 0x24, 0xc8, 0x00, 0x00, 0x00}},
    {.address = 0x354b700, .length = 9, .bytes = {0x48, 0x8b, 0x44, 0x24, 0x70, 0x48, 0x8b, 0x40, 0x08}},
}};
inline constexpr uint8_t JUMP_OPCODE = 0xe9;
// How much code besides the game's bytes a loop top's jump may lead to (his pieces are 64 bytes apart).
inline constexpr size_t PREFETCH_CODE_BYTES = 64;
// Where the game sends a part with shader set 1 or 2 as a draw of its own: per loop the jump and the store that puts
// the set back to 0. The loader's "same shader set" patch overwrites both with nops, and such parts then stay in one
// draw. Any other mix is code nobody read.
inline constexpr std::array<std::array<CodePlace, 2>, LOOP_COUNT> SET_PLACES = {{
    {{{.address = 0x354bba3, .length = 2, .bytes = {0x75, 0x1b}},
      {.address = 0x354bd20, .length = 8, .bytes = {0x41, 0xc7, 0x45, 0x20, 0x00, 0x00, 0x00, 0x00}}}},
    {{{.address = 0x354b728, .length = 2, .bytes = {0x75, 0x26}},
      {.address = 0x354b881, .length = 7, .bytes = {0xc7, 0x43, 0x20, 0x00, 0x00, 0x00, 0x00}}}},
}};
inline constexpr uint8_t NOP = 0x90;

// What a copy of a loop needs (PlaceCopies): its length and where in it the 32-bit displacements lie that point out of
// it, the calls' (0xe8) and the four forms of a data operand's. Every other jump stays inside its loop, and every other
// address in it is absolute.
inline constexpr std::array<uint16_t, 26> COLOUR_OUTSIDE = {
    0x39, 0x3e, 0x213, 0x298, 0x38e, 0x57b, 0x5e0, 0x5ef, 0x619, 0x627, 0x642, 0x65f, 0x686, 0x69c, 0x6b7, 0x6d3,
    0x6ee, 0x7cf, 0x83c, 0x875, 0x887, 0x951, 0x993, 0x99b, 0x9a3, 0x9ab};
inline constexpr std::array<uint16_t, 7> DEPTH_OUTSIDE = {0x2d, 0x32, 0x143, 0x1bd, 0x29f, 0x2d4, 0x38e};
struct LoopCode {
  uint32_t address = 0;
  uint32_t length = 0;
  std::span<const uint16_t> outside;
  SiteLabel entry = LABEL_COUNT;  // the site of our hook, whose window has the game's first bytes
  uint32_t copy_at = 0;           // in the block of PlaceCopies
};
inline constexpr std::array<LoopCode, LOOP_COUNT> LOOPS = {{
    {.address = COLOUR_LOOP, .length = 0x9af, .outside = COLOUR_OUTSIDE, .entry = LABEL_SOLDIER_COLOUR_LOOP, .copy_at = 0},
    {.address = DEPTH_LOOP, .length = 0x3b5, .outside = DEPTH_OUTSIDE, .entry = LABEL_SOLDIER_DEPTH_LOOP, .copy_at = 0x9c0},
}};
// Behind the copies: mov r11, <the count function>; jmp r11. The count function lies in the DLL, out of a call's reach;
// r11 is no argument and no saved register in the game's calling convention.
inline constexpr size_t COUNT_JUMP_AT = 0xd80;
inline constexpr size_t COUNT_JUMP_BYTES = 13;
inline constexpr size_t COPY_BYTES = COUNT_JUMP_AT + COUNT_JUMP_BYTES;
inline constexpr size_t COPY_ALIGNMENT = 64;
static_assert(LOOPS[LOOP_COLOUR].length <= LOOPS[LOOP_DEPTH].copy_at
              && LOOPS[LOOP_DEPTH].copy_at + LOOPS[LOOP_DEPTH].length <= COUNT_JUMP_AT
              && LOOPS[LOOP_DEPTH].copy_at % COPY_ALIGNMENT == 0 && COPY_BYTES <= PAGE_BYTES);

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
// function by what it draws, in bytes), the bytes of a record and the chunk's part count, at which a loop flushes.
inline constexpr size_t TRACKER_RECORD_BYTES = 0x88;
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
// Without the test key the first chunks of each start of at least START_CHECK_PARTS parts are checked (Begin), about 20
// frames of a big battle, and as many of the smaller ones, so that a map without a big chunk is checked too. A chunk
// that draws nothing is none of them. [OURS: a wrong follower test raises no fault in play, so nothing else would show
// it.]
inline constexpr uint32_t START_CHECKS = 64;
inline constexpr uint32_t START_CHECK_PARTS = 2048;
// So many chunks of at least START_CHECK_PARTS parts left to the game's loops in a row write one line with the reason:
// a row that never plays says so.
inline constexpr uint32_t LEFT_IN_A_ROW = 64;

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

// One of the two checks of a start, of the big chunks and of the small ones.
struct Check {
  uint32_t left = START_CHECKS;
  uint32_t chunks = 0;
  uint64_t parts = 0;
  uint64_t heads = 0;
  uint64_t draws = 0;
};
enum CheckSize : uint8_t { CHECK_BIG,
                           CHECK_SMALL,
                           CHECK_SIZE_COUNT };
// `live`, `sets_merge` and `copies` are set at the first game start, before any part is drawn; `live` goes off for the
// session at a fault. `thread`: the one thread that may play. The rest belongs to that thread alone.
struct State {
  std::atomic<bool> start_pending = false;
  std::atomic<bool> live = false;
  bool sets_merge = false;
  uint8_t* code = nullptr;  // the block for the copies, taken at init (PlaceCopies)
  std::array<uint8_t*, LOOP_COUNT> copies = {};
  std::atomic<uint32_t> thread = 0;
  const void* tracker = nullptr;  // of the running copy; null while none runs
  uint32_t start_before = 0;      // its ring offset at Begin
  uint32_t head_count = 0;
  uint32_t cursor = 0;              // the first head no draw has taken yet
  const void* last_mesh = nullptr;  // of the last draw
  bool fault = false;
  uint32_t passed_over = 0;  // parts whose records a draw has skipped since the start
  bool passed_over_logged = false;
  Check* check = nullptr;  // the copy runs with the game's list, draws are compared
  std::array<Check, CHECK_SIZE_COUNT> checks;
  uint32_t check_parts = START_CHECK_PARTS;  // the smallest chunk that is a big one for the checks
  uint32_t left_in_a_row = 0;                // chunks left to the game (LEFT_IN_A_ROW)
  bool left_logged = false;
  uint64_t played = 0;  // chunks played with the short list (the tests read it)
  ShortList short_list;
};
static State state;
static std::array<const uint8_t*, RUN_HEAD_LIMIT> heads = {};
static std::array<uint32_t, RUN_HEAD_LIMIT + 1> positions = {};  // the heads' places in the chunk, then its part count
static_assert(std::is_trivially_destructible_v<State> && std::is_trivially_destructible_v<RunMarks>);

template <typename T>
[[nodiscard]] static T Read(const void* base, size_t offset) noexcept {
  return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(base) + offset);
}

// CheckGameCode, PlaceCopies, MarkRuns and ExpandRuns are functions of their own for the tests, which call each alone.

// Whether the game's code in memory is the code the row was written for, and whether parts of one shader set stay in
// one draw (`sets_merge`: only when both loops say so; a head too many is harmless). The first difference is logged. A
// jump at a loop's top is followed to the first jump back behind the top. In front of it must stand a prefetch and then
// the game's bytes, or the game's bytes at the very start and then a prefetch, with at most PREFETCH_CODE_BYTES beside
// them; anything else there may do more than the game's loop, which our copy would leave out.
[[nodiscard]] static bool CheckGameCode(bool perffix_loaded, bool* sets_merge, const LoaderApi& loader) noexcept {
  constexpr const char* DIFFERS = "renodx_attila64: soldier runs: game code differs (%#x+%#x)";
  if (!battle_step::CheckCodeRanges(CODE_RANGES, {}, DIFFERS, loader)) return false;
  const auto holds_the_games = [](const CodePlace& place) {
    return std::memcmp(reinterpret_cast<const void*>(uintptr_t{place.address}), place.bytes.data(), place.length) == 0;
  };
  const auto jump_target = [](const uint8_t* jump) {
    return reinterpret_cast<uintptr_t>(jump) + trampoline::JUMP_BYTES + static_cast<intptr_t>(Read<int32_t>(jump, 1));
  };
  for (const CodePlace& top : LOOP_TOPS) {
    if (holds_the_games(top)) continue;
    const auto* const jump = reinterpret_cast<const uint8_t*>(uintptr_t{top.address});
    if (!perffix_loaded || *jump != JUMP_OPCODE) {
      loader.log(DIFFERS, top.address, top.length);
      return false;
    }
    const uintptr_t target = jump_target(jump);
    const auto* const code = reinterpret_cast<const uint8_t*>(target);
    const size_t code_bytes = PREFETCH_CODE_BYTES + top.length + trampoline::JUMP_BYTES;
    MEMORY_BASIC_INFORMATION memory = {};
    constexpr DWORD RUNS = PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    const bool readable = VirtualQuery(code, &memory, sizeof(memory)) != 0 && memory.State == MEM_COMMIT
                          && (memory.Protect & RUNS) != 0
                          && reinterpret_cast<uintptr_t>(memory.BaseAddress) + memory.RegionSize >= target + code_bytes;
    const auto prefetches = [](const uint8_t* first, const uint8_t* last) {
      constexpr std::array<uint8_t, 2> PREFETCH_OPCODE = {0x0f, 0x18};
      return std::search(first, last, PREFETCH_OPCODE.begin(), PREFETCH_OPCODE.end()) != last;
    };
    const auto is_top = [&top](const uint8_t* place) { return std::memcmp(place, top.bytes.data(), top.length) == 0; };
    bool prefetch_alone = false;
    for (size_t place = top.length; readable && place < top.length + PREFETCH_CODE_BYTES; ++place) {
      const uint8_t* const back = code + place;
      if (*back != JUMP_OPCODE || jump_target(back) != uintptr_t{top.address} + top.length) continue;
      const uint8_t* const last_bytes = back - top.length;
      prefetch_alone = (is_top(last_bytes) && prefetches(code, last_bytes))
                       || (is_top(code) && prefetches(code + top.length, back));
      break;
    }
    if (!prefetch_alone) {
      loader.log("renodx_attila64: soldier runs: the jump at %#x goes to code that is not a prefetch (%#llx)", top.address,
                 static_cast<unsigned long long>(target));
      return false;
    }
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

// Both loops copied into `state.code` from the game's memory, where CheckGameCode has just passed: the bytes as they
// are, but for our hook's and PerfFix's jumps, where the game's own go in, and the displacements that point out of a
// loop, which are moved along; the loops' draws go to `count_submit` instead of the submit function. A copy has no
// unwind data: no frame above either loop catches (the gates at the two sites), so a throw out of one ends the game with
// or without it. False, with one line, when a displacement does not reach from there or the block could not be written.
[[nodiscard]] static bool PlaceCopies(void* count_submit, const LoaderApi& loader) noexcept {
  std::array<uint8_t, COPY_BYTES> block = {};
  block.fill(0xcc);  // int3
  const auto block_address = reinterpret_cast<uintptr_t>(state.code);
  bool in_reach = true;
  for (size_t index = 0; index < LOOP_COUNT; ++index) {
    const LoopCode& loop = LOOPS[index];
    uint8_t* const copy = block.data() + loop.copy_at;
    std::memcpy(copy, reinterpret_cast<const void*>(uintptr_t{loop.address}), loop.length);
    std::memcpy(copy, SITES[loop.entry].window.data() + SITE_MARGIN, SITES[loop.entry].length);
    std::memcpy(copy + (LOOP_TOPS[index].address - loop.address), LOOP_TOPS[index].bytes.data(), LOOP_TOPS[index].length);
    for (const uint16_t place : loop.outside) {
      // From the displacement's end. An operand with a byte behind it (cmp byte [rip + d], 0) counts from the
      // instruction's end, in the copy as in the game, so the byte drops out.
      const uintptr_t from = uintptr_t{loop.address} + place + sizeof(int32_t);
      const uintptr_t copy_from = block_address + loop.copy_at + place + sizeof(int32_t);
      uintptr_t target = from + static_cast<intptr_t>(Read<int32_t>(copy, place));
      if (target == MESH_SUBMIT) {
        target = block_address + COUNT_JUMP_AT;
      }
      const auto distance = static_cast<int64_t>(target - copy_from);
      in_reach = in_reach && std::in_range<int32_t>(distance);
      const auto displacement = static_cast<int32_t>(distance);
      std::memcpy(copy + place, &displacement, sizeof(displacement));
    }
    state.copies[index] = state.code + loop.copy_at;
  }
  uint8_t* const count_jump = block.data() + COUNT_JUMP_AT;
  count_jump[0] = 0x49;
  count_jump[1] = 0xbb;
  std::memcpy(count_jump + 2, &count_submit, sizeof(count_submit));
  count_jump[10] = 0x41;
  count_jump[11] = 0xff;
  count_jump[12] = 0xe3;
  DWORD close_error = 0;
  if (!in_reach || !WriteNearCode(state.code, block, &close_error)) {
    loader.log("renodx_attila64: soldier runs: off (the loops' copies %s)",
               (in_reach ? "could not be written" : "are out of reach of the game's code"));
    return false;
  }
  if (close_error != 0) {
    loader.log("renodx_attila64: soldier runs: the loops' copies stay writable (error %lu)", close_error);
  }
  return true;
}

// The fields of a part that a branch of the colour loop tests (the depth loop tests the mesh and the bones page alone),
// in as few reads as their places allow, none outside them. Nobody writes them between the write task and the loop.
struct PartKey {
  const uint8_t* mesh = nullptr;
  uint32_t set = 0;
  __m128i textures = {};  // both texture arrays
  __m128i shading = {};   // the colour list (the low 8 bytes), the colour bank and the bones page
};
static_assert(PART_TEXTURES_2 == PART_TEXTURES_1 + 8 && PART_COLOUR_BANK == PART_COLOURS + 8
              && PART_BONES_PAGE == PART_COLOUR_BANK + 4);
[[nodiscard]] static PartKey ReadKey(const uint8_t* part) noexcept {
  return {.mesh = Read<const uint8_t*>(part, PART_MESH),
          .set = Read<uint32_t>(part, PART_SHADER_SET),
          .textures = _mm_loadu_si128(reinterpret_cast<const __m128i*>(part + PART_TEXTURES_1)),
          .shading = _mm_loadu_si128(reinterpret_cast<const __m128i*>(part + PART_COLOURS))};
}

// Whether `part`, right behind `before` in its chunk, changes nothing in either loop but the count.
[[nodiscard]] static bool Follower(const PartKey& before, const PartKey& part, bool sets_merge) noexcept {
  const auto colours_number = [](const PartKey& key) {
    const auto* colours = reinterpret_cast<const uint8_t*>(_mm_cvtsi128_si64(key.shading));
    return (colours == nullptr) ? 0xffffffffu : Read<uint32_t>(colours, COLOURS_NUMBER);
  };
  // One bit per equal byte.
  const int same_textures = _mm_movemask_epi8(_mm_cmpeq_epi8(before.textures, part.textures));
  const int same_shading = _mm_movemask_epi8(_mm_cmpeq_epi8(before.shading, part.shading));
  return before.mesh == part.mesh
         && Read<uint8_t>(part.mesh, MESH_PART_LIMITED) == 0
         && before.set == part.set
         && (part.set == 0 || sets_merge)
         && same_textures == 0xffff
         && (same_shading == 0xffff
             || ((same_shading >> 8) == 0xff && colours_number(before) == colours_number(part)));
}

// The heads of a write task's range [first, end) of `list`, whose chunk starts at `base`; not empty. Two tasks can
// share a word. A range past the marks' room marks nothing, and the loop hook then finds the chunk not covered.
static void MarkRuns(const void* list, const uint8_t* const* parts, uint32_t first, uint32_t end, uint32_t base) noexcept {
  if (first < base || end - base > RUN_MARK_LIMIT) return;
  const bool sets_merge = state.sets_merge;
  // The chunk's first part is a head whatever is in front of it, which is not read.
  PartKey before = ReadKey(parts[(first == base) ? first : (first - 1)]);
  uint64_t bits = 0;
  for (uint32_t index = first; index < end; ++index) {
    const uint32_t place = index - base;
    const PartKey part = ReadKey(parts[index]);
    if (index == base || !Follower(before, part, sets_merge)) {
      bits |= uint64_t{1} << (place % 64);
    }
    before = part;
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

// The loop hooks' first half, before the loop over [begin, end) of `list`: true = the chunk's heads are in
// state.short_list and the caller runs the copy of its loop, with the game's own list while state.check is set, else with
// the short one, and then End; false = the game's loop runs as it was called. Either way no mark is left. A second
// drawing thread ends the row for the session: it could take or clear marks the first one's write task is making.
[[nodiscard]] static bool Begin(const void* tracker, const void* list, uint32_t begin, uint32_t end,
                                const LoaderApi& loader) noexcept {
  if (!state.live.load(std::memory_order_relaxed)) return false;
  const uint32_t thread = GetCurrentThreadId();
  uint32_t player = 0;
  if (!state.thread.compare_exchange_strong(player, thread, std::memory_order_relaxed) && player != thread) {
    if (state.live.exchange(false, std::memory_order_relaxed)) {
      loader.log("renodx_attila64: soldier runs: a second thread draws soldiers, the game's loops run");
    }
    return false;
  }
  const uint32_t covered = marks.covered.exchange(0, std::memory_order_acquire);
  const uint32_t parts = end - begin;
  // What the copies hold of the loader's patch is what the loops held at the game's start; the patch can be taken back
  // or put in while the game runs (its test setting "flip"), between two frames.
  const auto unflipped = [](Loop loop) {
    const uint32_t address = SET_PLACES[loop].front().address;
    return *reinterpret_cast<const volatile uint8_t*>(uintptr_t{address})
           == state.copies[loop][address - LOOPS[loop].address];
  };
  // The words that can hold marks: with the chunk covered whole its own, else any (MarkRuns: covered parts are never
  // more than the marks' room).
  std::span<std::atomic<uint64_t>> words = marks.heads;
  const char* reason = nullptr;
  if (state.tracker != nullptr) {
    reason = "a loop inside a loop";
  } else if (covered == 0 || covered != parts) {
    reason = "its parts are not all marked";
  } else if (marks.list.load(std::memory_order_relaxed) != list || marks.base.load(std::memory_order_relaxed) != begin) {
    reason = "the marks are another list's";
  } else if (Read<uint32_t>(tracker, TRACKER_PENDING) != 0) {
    reason = "parts wait from before it";
  } else if (Read<uint32_t>(tracker, TRACKER_CHUNK_PARTS) < parts) {
    reason = "the loop would draw in between";
  } else if (Read<const void*>(tracker, TRACKER_TECHNIQUE) == nullptr
             && Read<const void*>(tracker, TRACKER_MESH)
                    == Read<const void*>(Read<const uint8_t* const*>(list, LIST_PARTS)[begin], PART_MESH)) {
    // The first parts are passed over although their mesh can have a technique by now and be drawn further on:
    // ExpandRuns would take those heads for the drawn ones.
    reason = "its first mesh is passed over";
  } else if (*reinterpret_cast<const volatile uint8_t*>(CONSTANT_CACHE_ON) == 0) {
    reason = "the constant cache is off";
  } else if (!unflipped(LOOP_COLOUR) || !unflipped(LOOP_DEPTH)) {
    reason = "the loader's patch changed";
  } else {
    // A chunk whose parts are mostly heads is not worth the detour: counted first, its words are only set back.
    words = words.first((parts + 63) / 64);
    uint32_t marked = 0;
    for (const std::atomic<uint64_t>& word : words) {
      marked += std::popcount(word.load(std::memory_order_relaxed));
    }
    if (marked > std::min(RUN_HEAD_LIMIT, parts / 2)) {
      reason = "mostly draw starts";
    }
  }
  const bool big = parts >= START_CHECK_PARTS;
  if (reason != nullptr) {
    for (std::atomic<uint64_t>& word : words) {
      word.store(0, std::memory_order_relaxed);
    }
    if (big && ++state.left_in_a_row >= LEFT_IN_A_ROW && !state.left_logged) {
      state.left_logged = true;
      loader.log("renodx_attila64: soldier runs: %u big chunks in a row were left to the game's loops, the last one: %s",
                 state.left_in_a_row, reason);
    }
    return false;
  }
  if (big) {
    state.left_in_a_row = 0;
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
  state.short_list = {.capacity = head_count, .count = head_count, .parts = heads.data()};
  state.head_count = head_count;
  state.cursor = 0;
  state.last_mesh = nullptr;
  state.fault = false;
  Check* const check = &state.checks[(parts >= state.check_parts) ? CHECK_BIG : CHECK_SMALL];
  state.check = ((check->left != 0) ? check : nullptr);
  state.start_before = Read<uint32_t>(tracker, TRACKER_START);
  state.tracker = tracker;
  return true;
}

// CountedSubmit's part, for a draw of `count` heads (not 0) of `mesh` in Begin's copy: how many parts they stand for.
// The loop passes over the parts of a mesh without a technique uncounted, so their heads are stepped over. Their
// records are in the ring all the same: the write task writes every part of the chunk, and the game's loop forgets it, so
// each later draw of the chunk would read the records of the parts before its own (another soldier's matrix and place in
// the bones page: giant shapes). `start`, the draw's ring offset, is raised past them here. In a check the count is
// already in parts and comes back as it is; it must be the next heads' runs exactly.
[[nodiscard]] static uint32_t ExpandRuns(const void* mesh, uint32_t count, uint32_t* start) noexcept {
  const auto is_next = [mesh] {
    return state.cursor < state.head_count && Read<const void*>(heads[state.cursor], PART_MESH) == mesh;
  };
  uint32_t passed_over = 0;
  while (state.cursor < state.head_count && !is_next()) {
    passed_over += positions[state.cursor + 1] - positions[state.cursor];
    ++state.cursor;
  }
  if (state.cursor < state.head_count) {
    *start += passed_over * Read<uint32_t>(state.tracker, TRACKER_RECORD_BYTES);
    state.passed_over += passed_over;
  }
  state.last_mesh = mesh;
  if (state.check != nullptr) {
    ++state.check->draws;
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

// The loop hooks' second half, behind the copy: heads left over must be of meshes no draw came for, and a ring offset
// that moved is a draw that must have been counted. A fault ends the row for the session: a checked chunk was still drawn
// with the game's own list, the one a fault in play was found in was not. A checked chunk that drew nothing (no shader
// ready yet) has proven nothing: it is not counted and the check goes on.
static void End(const LoaderApi& loader) noexcept {
  const bool drew = Read<uint32_t>(state.tracker, TRACKER_START) != state.start_before;
  state.tracker = nullptr;
  if (state.passed_over != 0 && !state.passed_over_logged) {
    state.passed_over_logged = true;
    loader.log("renodx_attila64: soldiers without a shader yet: %u parts passed over in one chunk, the records behind them"
               " stay in place",
               state.passed_over);
  }
  if (state.last_mesh == nullptr) {
    state.fault = state.fault || drew;
  } else {
    for (uint32_t head = state.cursor; head < state.head_count; ++head) {
      state.fault = state.fault || Read<const void*>(heads[head], PART_MESH) == state.last_mesh;
    }
  }
  if (Check* const check = state.check; check != nullptr) {
    if (state.last_mesh == nullptr && !drew) return;
    ++check->chunks;
    check->parts += positions[state.head_count];
    check->heads += state.head_count;
    --check->left;
    // A check over a whole battle (the test key) says how far it is now and then.
    if (state.fault || check->left == 0 || (check->chunks >= START_CHECKS && std::has_single_bit(check->chunks))) {
      loader.log("renodx_attila64: soldier runs: check: %u %schunks, %llu parts, %llu heads, %llu draws, %u differ%s%s",
                 check->chunks, ((check == &state.checks[CHECK_SMALL]) ? "small " : ""), check->parts, check->heads,
                 check->draws, (state.fault ? 1u : 0u), ((check->draws == 0) ? ", FAIL: no draw was counted" : ""),
                 (state.fault ? ", the game's loops run" : ""));
    }
  } else {
    ++state.played;
    if (state.fault) {
      loader.log("renodx_attila64: soldier runs: a draw did not match its heads, the game's loops run");
    }
  }
  if (state.fault) {
    state.live.store(false, std::memory_order_relaxed);
  }
}

}  // namespace twattila::attila64_plugin::soldier_runs
