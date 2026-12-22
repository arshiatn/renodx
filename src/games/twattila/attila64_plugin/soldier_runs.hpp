/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>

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

// `live` and `sets_merge` are set at the first game start, before any part is drawn.
struct State {
  std::atomic<bool> start_pending = false;
  std::atomic<bool> live = false;
  bool sets_merge = false;
};
static State state;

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

}  // namespace twattila::attila64_plugin::soldier_runs
