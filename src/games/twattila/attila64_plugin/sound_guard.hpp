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
#include <cstdio>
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
// in any of SOUND_RANGES this row writes nothing (CheckGameCode). 7.7.1's writes reach the sites' own windows (a real
// start, 12-11: all five sites differed): a site whose branch to the mix another guard holds counts as such a range
// (OtherGuardAt), by the shape of what stands there and never by its bytes.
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
// Each site is the field of a range of its own (OtherGuardAt reads a site's range).
static_assert(std::ranges::all_of(SITES, [](const Site& site) {
  return site.row != ROW_SOUND_GUARD || std::ranges::count(SOUND_RANGES, site.address, &SoundRange::field) == 1;
}), "each of the sound guard row's sites is the field of exactly one range");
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
// A site's own 16-byte windows are CheckSite's: bytes there that are not the game's refuse the row, unless they are
// another guard's by OtherGuardAt, whose ranges the caller passes as `other_guard_ranges` (one bit each in table
// order): they count as ranges that differ, whatever their hash says (a range's hash leaves its site's field out).
[[nodiscard]] inline bool CheckGameCode(const LoaderApi& api, std::span<const SoundRange> ranges,
                                        uintptr_t minimum_address, uint32_t other_guard_ranges) {
  if (minimum_address != NULL_PARTITION_END) {
    api.log("renodx_attila64: sound guard: this system's lowest address is %#zx, not %#zx: ours left out, sites checked "
            "only",
            minimum_address, NULL_PARTITION_END);
    return false;
  }
  const uint32_t differing = DifferingRanges(ranges) | other_guard_ranges;
  if (differing == 0) return true;
  api.log("renodx_attila64: sound guard: game code at %#x is not the game's (another guard; ranges %#x): ours left out, "
          "sites checked only",
          ranges[std::countr_zero(differing)].lo, differing);
  return false;
}

// Whether another guard holds the branch to the mix at `site`, whose window CheckSite found not to be the game's
// (`range`: the site's own, from the place PerfFix 7.7.1 lists to the branch's end). Read only, and decided by shape,
// with no byte of anyone's code in this file:
// - the branch itself, when everything of the window but its rel32 is the game's (so the game's own call or jmp
//   opcode stands in front of it): it goes where the rel32 now points;
// - else a jump at the range's first byte (jmp rel32, or jmp [rip+0] with its 8-byte address behind it), when the 16
//   bytes behind the site are the game's: the game's code from that place to the branch is replaced as one piece.
// Another guard's it is when PerfFix is loaded (`perffix_loaded`: init's own answer, his module or his mutex) and that
// destination is committed executable memory outside the game that belongs to no module (a relay of someone's, as
// ours is) or to the module named perffix64.dll. Nothing ties the relay to PerfFix beyond that: another mod's hook
// of the same shape beside a loaded PerfFix reads the same, and the row then only stays out (it writes nothing in
// any site once one range is held). Code in any other module's image, and anything else, stays unknown code, and the
// site's refusal stands. One line either way says what was found (the window's hash, the shape, the destination and
// whose memory it is): the next start under another version is its own record.
[[nodiscard]] inline bool OtherGuardAt(const LoaderApi& api, const Site& site, const SoundRange& range,
                                       bool perffix_loaded) {
  const auto* live = reinterpret_cast<const uint8_t*>(uintptr_t{site.address});
  const bool behind_is_games =
      std::memcmp(live + site.length, site.window.data() + SITE_MARGIN + site.length, SITE_MARGIN) == 0;
  const bool front_is_games = std::memcmp(live - SITE_MARGIN, site.window.data(), SITE_MARGIN) == 0;
  const auto* range_start = reinterpret_cast<const uint8_t*>(uintptr_t{range.lo});
  const char* shape = "no branch read";
  uintptr_t target = 0;
  if (front_is_games && behind_is_games) {
    int32_t displacement = 0;
    std::memcpy(&displacement, live, sizeof(displacement));
    shape = "its branch goes";
    target = uintptr_t{site.address} + site.length + displacement;
  } else if (behind_is_games && range_start[0] == 0xe9) {
    int32_t displacement = 0;
    std::memcpy(&displacement, range_start + 1, sizeof(displacement));
    shape = "a jump at its range's start goes";
    target = uintptr_t{range.lo} + trampoline::JUMP_BYTES + displacement;
  } else if (constexpr std::array<uint8_t, 6> JUMP_THROUGH_NEXT_QWORD = {0xff, 0x25, 0x00, 0x00, 0x00, 0x00};
             behind_is_games
             && std::memcmp(range_start, JUMP_THROUGH_NEXT_QWORD.data(), JUMP_THROUGH_NEXT_QWORD.size()) == 0) {
    shape = "a jump at its range's start goes";
    std::memcpy(&target, range_start + JUMP_THROUGH_NEXT_QWORD.size(), sizeof(target));
  }
  constexpr DWORD EXECUTABLE = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
  MEMORY_BASIC_INFORMATION region = {};
  char owner[64] = "no memory";
  bool code_outside_game = false;
  if (target == 0) {
    std::snprintf(owner, sizeof(owner), "nothing");
  } else if (target >= api.game_lo && target < api.game_hi) {
    std::snprintf(owner, sizeof(owner), "the game");
  } else if (VirtualQuery(reinterpret_cast<const void*>(target), &region, sizeof(region)) != 0
             && region.State == MEM_COMMIT) {
    code_outside_game = (region.Protect & EXECUTABLE) != 0 && (region.Protect & PAGE_GUARD) == 0
                        && (region.Type != MEM_IMAGE || region.AllocationBase == GetModuleHandleW(L"perffix64.dll"));
    char path[MAX_PATH] = {};
    if (region.Type == MEM_IMAGE
        && GetModuleFileNameA(static_cast<HMODULE>(region.AllocationBase), path, sizeof(path)) != 0) {
      const char* name = std::strrchr(path, '\\');
      std::snprintf(owner, sizeof(owner), "%s", ((name != nullptr) ? (name + 1) : path));
    } else if (region.Type == MEM_IMAGE) {
      std::snprintf(owner, sizeof(owner), "an image that is no loaded module");
    } else {
      std::snprintf(owner, sizeof(owner), "%s",
                    (code_outside_game ? "code outside every module" : "memory that is no code"));
    }
  }
  const bool other_guard = code_outside_game && perffix_loaded;
  api.log("renodx_attila64: sound guard: site %#x is not the game's (window %016llx): %s to %#zx in %s, perffix64 %s: %s",
          site.address,
          battle_step::Fnv1a<uint64_t>(live - SITE_MARGIN, (2 * SITE_MARGIN) + site.length), shape, target, owner,
          (perffix_loaded ? "loaded" : "not loaded"), (other_guard ? "another guard's" : "unknown code"));
  return other_guard;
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
