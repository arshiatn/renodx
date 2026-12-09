/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

#include "battle_step.hpp"
#include "loader_api.h"
#include "patcher.hpp"
#include "sites.h"
#include "trampoline.hpp"

// The sound guard (row ROW_SOUND_GUARD): the game's gain-ramp mix (sites.h SOUND_MIX; rdi = source, rsi = destination,
// xmm0 = start gain, xmm1 = gain step, edx = frames) reads and writes its buffers at least once unless both gains are
// zero, so a voice whose buffer could not be allocated (a full sound pool in a huge battle) makes it touch address 0
// plus a channel offset. Each of the game's five direct branches to the mix (four calls, one tail jump; the row's
// sites, the rel32 of each) goes to one relay in code near the game instead, which passes the call on unless a buffer
// lies in the null partition. The mix itself is never written.
// Ours, and why: PerfFix (all rights reserved) guards the same case and nothing of it is used here; the callers, the
// mix's registers and the bound are read from the game's file and from Windows' documented address space. PerfFix
// 7.5 writes at the mix's entry and 7.7.1 lists five more places on the callers' side, so with another guard's bytes
// in any of SOUND_RANGES this row writes nothing (CheckGameCode).
namespace twattila::attila64_plugin::sound_guard {

// The end of Windows' null-pointer partition (Microsoft Learn, "Virtual Address Space": no allocation below 64 KB), the
// relay's bound; init compares it with GetSystemInfo's lpMinimumApplicationAddress. A null buffer plus the game's
// offset (channel x 4 x frames, 16-bit frames) stays below it for up to 16 channels at 1024 frames (15 x 4096 = 61440);
// a wider setup is not caught.
inline constexpr uintptr_t NULL_PARTITION_END = 0x10000;

// The relay, entered with a return address on the stack from every site (a call pushes its own, the tail jump has its
// caller's): forward with jmp, skip with ret, so every call is still answered by one ret. Unsigned compares. The
// forward path writes the flags only, the skip path the flags and rax; the mix writes rax, rdx, xmm2 and the flags on
// every path, so no caller can hold a value in what a skip changes.
// deviation: game_code.hpp's stubs leave every register as the game's code does; after a skip rax holds our byte's
// address and rdx and xmm2 the caller's values, where the mix would have left its own.
// A skip leaves the voice silent for one buffer and stores 1 in a byte of the plugin's own data (never in this
// executable code), which the battle tick reports once.
// One instruction per line, as assembled (clang, x86-64, Intel syntax); offsets from the relay's start.
inline constexpr std::array<uint8_t, 0x25> RELAY = {
    /* +0x00 cmp rdi, 0x10000 */ 0x48, 0x81, 0xff, 0x00, 0x00, 0x01, 0x00,
    /* +0x07 jb 0x17 */ 0x72, 0x0e,
    /* +0x09 cmp rsi, 0x10000 */ 0x48, 0x81, 0xfe, 0x00, 0x00, 0x01, 0x00,
    /* +0x10 jb 0x17 */ 0x72, 0x05,
    /* +0x12 jmp <the mix> */ 0xe9, 0x00, 0x00, 0x00, 0x00,
    /* +0x17 mov rax, <the first-skip byte> */ 0x48, 0xb8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    /* +0x21 mov byte ptr [rax], 1 */ 0xc6, 0x00, 0x01,
    /* +0x24 ret */ 0xc3,
};
// The row's sites: each the 4-byte rel32 of a direct call or jmp to the mix.
inline constexpr size_t SITE_COUNT = std::ranges::count(SITES, ROW_SOUND_GUARD, &Site::row);
static_assert(SITE_COUNT == 5 && std::ranges::all_of(SITES, [](const Site& site) {
  return site.row != ROW_SOUND_GUARD || (site.kind == SITE_PATCH && site.length == sizeof(uint32_t));
}), "the sound guard row's five sites are patch sites of one rel32 each");
// The mix is never written and never compared as a neighbour: no site of any row has it, or the 16 bytes around it,
// in its window.
static_assert(std::ranges::none_of(SITES, [](const Site& site) {
  return site.address - SITE_MARGIN < SOUND_MIX_END + SITE_MARGIN
         && site.address + site.length + SITE_MARGIN > SOUND_MIX - SITE_MARGIN;
}), "no site's window meets the mix or the 16 bytes around it");
inline constexpr size_t RELAY_JUMP = 0x12;
inline constexpr size_t RELAY_BYTE_ADDRESS = 0x19;
static_assert(RELAY[RELAY_JUMP] == 0xe9 && RELAY[RELAY_BYTE_ADDRESS - 2] == 0x48 && RELAY[RELAY_BYTE_ADDRESS - 1] == 0xb8);

// The relay's bytes for where it will run: its jump to `mix` and the address of the first-skip byte.
[[nodiscard]] inline std::array<uint8_t, RELAY.size()> FillRelay(uintptr_t relay_address, uintptr_t mix,
                                                                 uintptr_t first_skip_byte) {
  std::array<uint8_t, RELAY.size()> relay = RELAY;
  const auto displacement = static_cast<uint32_t>(mix - (relay_address + RELAY_JUMP + trampoline::JUMP_BYTES));
  std::memcpy(relay.data() + RELAY_JUMP + 1, &displacement, sizeof(displacement));
  std::memcpy(relay.data() + RELAY_BYTE_ADDRESS, &first_skip_byte, sizeof(first_skip_byte));
  return relay;
}

// Which of `ranges` do not hold the bytes their hash was made of, one bit each in table order (0: all are the game's).
// A range's hash leaves out the 4 bytes of the row's site inside it, which hold the game's rel32 before the row's write
// and ours after it, so init and the game's start read it the same way.
[[nodiscard]] inline uint32_t DifferingRanges(std::span<const SoundRange> ranges) {
  uint32_t differing = 0;
  for (size_t index = 0; index < ranges.size(); ++index) {
    const SoundRange& range = ranges[index];
    uint64_t hash =
        battle_step::Fnv1a<uint64_t>(reinterpret_cast<const uint8_t*>(uintptr_t{range.lo}), range.field - range.lo);
    if (range.field != range.hi) {
      const uint32_t behind_field = range.field + sizeof(uint32_t);
      hash = battle_step::Fnv1a<uint64_t>(reinterpret_cast<const uint8_t*>(uintptr_t{behind_field}),
                                          range.hi - behind_field, hash);
    }
    if (hash != range.hash) {
      differing |= 1u << index;
    }
  }
  return differing;
}

// The row's own check, before any write and before any code memory is taken: true when the row may write its sites.
// False, each with one line, when the relay's bound is not this system's (`minimum_address`: GetSystemInfo's
// lpMinimumApplicationAddress) or when a range is not the game's: another guard was here first, and the row's sites
// are then only checked. The line names the first range that differs and all of them as a mask in table order.
// A site's own 16-byte windows are CheckSite's, and bytes of another guard there refuse the row instead. For the
// places PerfFix 7.7.1 lists, a write would have to be longer than 18 bytes at 0x36f9260, 37 at 0x36fbb08, 43 at
// 0x3726170, 72 at 0x3726222 or 45 at 0x37262f0 to reach a window: a 5- or 14-byte jump at any of them stays in the
// ranges here.
[[nodiscard]] inline bool CheckGameCode(const LoaderApi& api, std::span<const SoundRange> ranges,
                                        uintptr_t minimum_address) {
  if (minimum_address != NULL_PARTITION_END) {
    api.log("renodx_attila64: sound guard: this system's lowest address is %#zx, not %#zx: ours left out, sites checked "
            "only",
            minimum_address, NULL_PARTITION_END);
    return false;
  }
  const uint32_t differing = DifferingRanges(ranges);
  if (differing == 0) return true;
  api.log("renodx_attila64: sound guard: game code at %#x is not the game's (another guard; ranges %#x): ours left out, "
          "sites checked only",
          ranges[std::countr_zero(differing)].lo, differing);
  return false;
}

// The row's step, once CheckGameCode and every site's CheckSite passed: exactly the relay's bytes of code near the
// game (no alignment, no lead: it reads no slot and its page is not written while the game runs), filled for where it
// lies and whole before a site points at it, then the row's sites one by one through the loader, each with its
// line. NO_MEMORY without code memory or with the relay out of a rel32's reach of the mix or of a site, before any
// write; a site the loader refuses ends the row, and the caller's withdraw loop takes the earlier ones out again.
// *relay_address: where the relay is.
[[nodiscard]] inline Refusal Install(const LoaderApi& api, uintptr_t first_skip_byte, std::span<AppliedSite> applied,
                                     uintptr_t* relay_address) {
  auto* memory = static_cast<uint8_t*>(api.code_near_game(RELAY.size()));
  *relay_address = reinterpret_cast<uintptr_t>(memory);
  bool in_reach = memory != nullptr && trampoline::InJumpReach(*relay_address + RELAY_JUMP, SOUND_MIX);
  for (const Site& site : SITES) {
    // The site is the rel32 of a 5-byte call or jmp.
    in_reach = in_reach && (site.row != ROW_SOUND_GUARD || trampoline::InJumpReach(site.address - 1, *relay_address));
  }
  Refusal row_refusal = REFUSAL_NONE;
  DWORD close_error = 0;
  if (!in_reach) {
    row_refusal = REFUSAL_NO_MEMORY;
  } else if (!WriteNearCode(memory, FillRelay(*relay_address, SOUND_MIX, first_skip_byte), &close_error)) {
    row_refusal = REFUSAL_WRITE_FAILED;
  } else if (close_error != 0) {
    api.log("renodx_attila64: sound guard: its code near the game stays writable (error %lu)", close_error);
  }
  Refusal first_refusal = row_refusal;
  for (const Site& site : SITES) {
    if (site.row != ROW_SOUND_GUARD) continue;
    Refusal refusal = row_refusal;
    if (refusal == REFUSAL_NONE) {
      const auto displacement = static_cast<uint32_t>(*relay_address - (uintptr_t{site.address} + site.length));
      refusal = ApplyPatch(api, site, reinterpret_cast<const uint8_t*>(&displacement), &applied[site.label]);
    }
    if (refusal == REFUSAL_NONE) {
      api.log("renodx_attila64: site %s %#x: applied", LABEL_WORDS[site.label], site.address);
      continue;
    }
    api.log("renodx_attila64: site %s %#x: skipped (%s)", LABEL_WORDS[site.label], site.address, REFUSAL_WORDS[refusal]);
    if (row_refusal == REFUSAL_NONE) {
      // The row's later sites are not tried.
      first_refusal = refusal;
      row_refusal = REFUSAL_ROW;
    }
  }
  return first_refusal;
}

}  // namespace twattila::attila64_plugin::sound_guard
