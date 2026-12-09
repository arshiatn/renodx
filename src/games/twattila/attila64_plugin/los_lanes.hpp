/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <immintrin.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <utility>

#include "battle_step.hpp"
#include "loader_api.h"
#include "los_lanes.h"
#include "patcher.hpp"
#include "sites.h"

// The line-of-sight lanes: the game's visibility raster draws each triangle row by row and, per cell of a row's
// span, computes a depth at the cell's four corners (an unprojection, a line-plane intersection, seven divisions a
// corner, one corner after the other), folds them into the cell's depth and tests it against the view's depth
// buffer. The stub (los_lanes.h LANES) takes the row loop's way into that cell loop and computes a span's corners
// 8 to an AVX2 vector, each corner once, with the game's own single-precision operations in the game's order and
// with the game's operand order per instruction (no fused multiply-add, no reciprocal, no stepping from corner to
// corner; the generator checks the assembled operand order against the source's), then walks the cells in the
// game's order: the game's compare-and-move fold, the depth test, the depth write, the early return and the image's
// set-pixel (inlined: the stub calls nothing). Every corner the stub computes is one the game computes for the same
// span, so the bits it writes are the game's.
// It leaves the span to the game's own cell loop when the span has at most two cells, when the view's size is above
// the game's largest (1024), when the colour object is not the game's image type, or when a floating-point exception
// is unmasked (a lane the game would not have run could trap). It never writes MXCSR: its status bits may hold more
// than the game's would after a span with a failed corner, and nothing in the game reads them.
// The depth load behind a chunk's last cell is a masked load (vmaskmovps) and must not fault there: Intel's manual
// promises that for masked-out elements, AMD's leaves it to the implementation. The tests' no-access pages show it on
// the CPU they run on (Zen 4 so far); the placement check has no such page.
// The site is no entry of sites.h SITES and its game code no HELD range of a row: its step (Install) runs after the
// game code row is final, stands on its own table (los_lanes.h HELD) and, whatever it finds, leaves every row as it
// was. The stub lies in memory of the plugin's own; near the game it needs 8 bytes for its address.
// Prior art: lanes over pixels with masks (Hasselgren, Andersson, Akenine-Moller, "Masked Software Occlusion
// Culling", HPG 2016; Abrash, "Rasterization on Larrabee", 2009). Ours, and why: their edge functions, stepping and
// hierarchical depth change which cells pass; here only the evaluation of the game's own corner function is shared
// and laned.
namespace twattila::attila64_plugin::los_lanes {

// The way-in thunk's argument (los_lanes.h ENTER): one row span of a triangle's last row, as the game's frame holds
// it at the site, and what came back behind the game's own ret.
struct EnterFrame {
  uint64_t view = 0;
  uint64_t plane = 0;
  uint64_t camera = 0;
  uint64_t colour = 0;
  uint64_t options = 0;
  int64_t row = 0;
  uint32_t first_cell = 0;
  uint32_t end_cell = 0;
  uint64_t entry = SITE;
  uint64_t returned = 0;  // al
  uint64_t rbx = 0;
  uint64_t rbp = 0;
  uint64_t r12 = 0;
  uint64_t r13 = 0;
  uint64_t r14 = 0;
  uint64_t r15 = 0;
};
static_assert(offsetof(EnterFrame, options) == 0x20 && offsetof(EnterFrame, row) == 0x28
              && offsetof(EnterFrame, first_cell) == 0x30 && offsetof(EnterFrame, end_cell) == 0x34
              && offsetof(EnterFrame, entry) == 0x38 && offsetof(EnterFrame, returned) == 0x40
              && offsetof(EnterFrame, r15) == 0x70);
using EnterFn = void (*)(EnterFrame*);

// The view's and the image's fields the raster reads, and the camera block's size.
inline constexpr size_t VIEW_FAR = 0x50;
inline constexpr size_t VIEW_SIZE = 0x5c;
inline constexpr size_t VIEW_IMAGE = 0x60;
inline constexpr size_t VIEW_DEPTH = 0x70;
inline constexpr size_t VIEW_BYTES = 0x78;
inline constexpr size_t IMAGE_STRIDE = 0x8;
inline constexpr size_t IMAGE_PIXELS = 0x18;
inline constexpr size_t IMAGE_BYTES = 0x20;
inline constexpr size_t CAMERA_FLOATS = 0x98 / sizeof(float);
inline constexpr size_t CAMERA_MATRIX = 0x58 / sizeof(float);

// The block of the plugin's own memory: the stub, then the way-in thunk and the site-only thunk, each on a cache
// line of its own.
inline constexpr size_t ENTER_OFFSET = (LANES.size() + 63) & ~size_t{63};
inline constexpr size_t SITE_ONLY_OFFSET = (ENTER_OFFSET + ENTER.size() + 63) & ~size_t{63};
inline constexpr size_t BLOCK_BYTES = SITE_ONLY_OFFSET + SITE_ONLY.size();
static_assert(LANES.size() <= 0x800, "the stub is at most 2 KiB");
static_assert(HELD.size() <= 32 && std::ranges::all_of(HELD, [](const HeldRange& range) { return range.lo < range.hi; }),
              "one bit of a uint32_t for every held range, none empty");
// The site as written: jmp qword ptr [rip + slot]; nop.
inline constexpr size_t SITE_JUMP_END = 6;
inline constexpr uint32_t FOREIGN_MARGIN = 64;
// No site of any row, no square root site and no foreign range lies in what the step hashes or within 64 bytes of
// it: a hash would then hold bytes that we or the loader write.
[[nodiscard]] constexpr bool NearHeld(uint32_t lo, uint32_t hi, uint32_t margin) {
  return std::ranges::any_of(HELD, [=](const HeldRange& range) {
    return lo < range.hi + margin && hi + margin > range.lo;
  }) || (lo < SITE + SITE_BYTES.size() + margin && hi + margin > SITE);
}
static_assert(std::ranges::none_of(SITES, [](const Site& site) {
  return NearHeld(site.address - SITE_MARGIN, site.address + site.length + SITE_MARGIN, 0);
}), "no site's window meets the line-of-sight lanes' site or held ranges");
static_assert(std::ranges::none_of(SQRT_CALLS, [](uint32_t address) { return NearHeld(address, address + 5, 0); })
              && std::ranges::none_of(SQRT_TAIL_JUMPS, [](uint32_t address) { return NearHeld(address, address + 5, 0); }),
              "no square root site lies in the line-of-sight lanes' held ranges");
static_assert(std::ranges::none_of(FOREIGN, [](const Foreign& entry) {
  return NearHeld(entry.address, entry.address + std::max<uint32_t>(entry.length, 1), FOREIGN_MARGIN);
}), "no foreign range within 64 bytes of the line-of-sight lanes' site or held ranges");

// What Install placed: the block, the 8-byte slot near the game, the site's bytes as written.
struct Placement {
  uint8_t* block = nullptr;
  uintptr_t slot = 0;
  std::array<uint8_t, SITE_BYTES.size()> written = {};
  bool in = false;
};

// Which of HELD do not hold the bytes their hash was made of, one bit each in table order (0: all are the game's).
[[nodiscard]] inline uint32_t DifferingRanges() {
  uint32_t differing = 0;
  for (size_t index = 0; index < HELD.size(); ++index) {
    const HeldRange& range = HELD[index];
    if (battle_step::Fnv1a<uint64_t>(reinterpret_cast<const uint8_t*>(uintptr_t{range.lo}), range.hi - range.lo)
        != range.hash) {
      differing |= 1u << index;
    }
  }
  return differing;
}

// Whether the site holds exactly `bytes`: the game's, or ours as written. The loader's answer to a write is never
// taken for this.
[[nodiscard]] inline bool SiteHolds(std::span<const uint8_t, SITE_BYTES.size()> bytes) {
  return std::memcmp(reinterpret_cast<const void*>(uintptr_t{SITE}), bytes.data(), bytes.size()) == 0;
}

// `target` into the site's slot; false when the slot could not be written. The slot is 8-aligned, so the copy is one
// 8-byte store; a move from the stub to SITE_ONLY changes bytes 0 and 1 only (the block is VirtualAlloc's: 64 KB-aligned
// and smaller).
[[nodiscard]] inline bool WriteSlot(const LoaderApi& api, uintptr_t slot, uintptr_t target) {
  DWORD close_error = 0;
  if (!WriteNearCode(reinterpret_cast<uint8_t*>(slot), {reinterpret_cast<const uint8_t*>(&target), sizeof(target)},
                     &close_error)) {
    return false;
  }
  if (close_error != 0) {
    api.log("renodx_attila64: line of sight lanes: its slot near the game stays writable (error %lu)", close_error);
  }
  return true;
}

// The step: `stub` (LANES, or a test's wrong copy of it) and the way-in thunk into memory of the plugin's own,
// executable before anything points at it; the stub's address into 8 bytes of code near the game; then the site
// through the loader. Before the write and after it the placement check runs 16 built-in spans through the site on
// a small view of its own (every option combination, a span the stub leaves to the game, a +0 / -0 tie, both chunk
// forms, the view's first and last row and column): the depth buffer, the image and the return bit must be the same
// with the game's code and with ours, else the site's bytes go back. A placement test (the slot, the ways out, this
// CPU); that the stub is the game's code for every input is the tests' proof.
// placement->in when the site is written, with the stub's line. One line otherwise, and nothing of the game's is
// changed: the site or a held range is not the game's, no memory, no slot in a 32-bit displacement's reach, a refused
// or failed write, a failed check. The cases that leave our jump in the site without placement->in: a write that left
// neither the game's bytes nor ours (left as it is, the block kept), and a failed check whose put-back the loader
// refuses; the slot then goes to the site's own two branches (SITE_ONLY), and where even that write fails the line
// says so in capitals.
// The site's bytes decide what was written, not the loader's answer.
inline void Install(const LoaderApi& api, std::span<const uint8_t> stub, Placement* placement) {
  if (stub.size() > ENTER_OFFSET) {
    api.log("renodx_attila64: line of sight lanes: a stub of %zu bytes does not fit, left out", stub.size());
    return;
  }
  if (!SiteHolds(SITE_BYTES)) {
    api.log("renodx_attila64: line of sight lanes: the site %#x is not the game's, left out", SITE);
    return;
  }
  if (const uint32_t differing = DifferingRanges(); differing != 0) {
    api.log("renodx_attila64: line of sight lanes: game code or data at %#x is not the game's (ranges %#x), left out",
            HELD[std::countr_zero(differing)].lo, differing);
    return;
  }
  auto* block = static_cast<uint8_t*>(VirtualAlloc(nullptr, BLOCK_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  if (block == nullptr) {
    api.log("renodx_attila64: line of sight lanes: no memory for the stub (error %lu), left out", GetLastError());
    return;
  }
  std::ranges::copy(stub, block);
  std::ranges::copy(ENTER, block + ENTER_OFFSET);
  std::ranges::copy(SITE_ONLY, block + SITE_ONLY_OFFSET);
  DWORD protection = 0;
  if (VirtualProtect(block, BLOCK_BYTES, PAGE_EXECUTE_READ, &protection) == FALSE
      || FlushInstructionCache(GetCurrentProcess(), block, BLOCK_BYTES) == FALSE) {
    api.log("renodx_attila64: line of sight lanes: the stub not made executable (error %lu), left out", GetLastError());
    VirtualFree(block, 0, MEM_RELEASE);
    return;
  }
  // The slot: 8 bytes, 8-aligned (one request of 15), in reach of the site's 32-bit displacement.
  auto* near_code = static_cast<uint8_t*>(api.code_near_game((sizeof(uintptr_t) - 1) + sizeof(uintptr_t)));
  const uintptr_t slot =
      (reinterpret_cast<uintptr_t>(near_code) + (sizeof(uintptr_t) - 1)) & ~(sizeof(uintptr_t) - 1);
  if (near_code == nullptr
      || !std::in_range<int32_t>(static_cast<int64_t>(slot) - static_cast<int64_t>(SITE + SITE_JUMP_END))
      || !WriteSlot(api, slot, reinterpret_cast<uintptr_t>(block))) {
    api.log("renodx_attila64: line of sight lanes: no code near the game for its slot, left out");
    VirtualFree(block, 0, MEM_RELEASE);
    return;
  }

  // The placement check's 16 spans through the site as it is now: the hash of every span's depth buffer, image and
  // return bit. With every floating-point exception masked for its length (the stub leaves a span to the game's loop
  // otherwise, and the check would compare the game's loop with itself); MXCSR is put back as it was.
  const auto check_spans = [enter = reinterpret_cast<EnterFn>(block + ENTER_OFFSET)] {
    const uint32_t mxcsr = _mm_getcsr();
    _mm_setcsr(_MM_MASK_MASK);
    constexpr uint32_t SIZE = 16;
    struct Span {
      uint8_t options = 0;
      uint8_t row = 0;
      uint8_t first_cell = 0;
      uint8_t end_cell = 0;
      bool zero_tie = false;
    };
    constexpr std::array<Span, 16> SPANS = {{
        {.options = 0, .row = 2, .first_cell = 0, .end_cell = 3},
        {.options = 1, .row = 3, .first_cell = 1, .end_cell = 5},
        {.options = 2, .row = 4, .first_cell = 2, .end_cell = 7},
        {.options = 3, .row = 5, .first_cell = 3, .end_cell = 9},
        {.options = 8, .row = 6, .first_cell = 0, .end_cell = 7},
        {.options = 9, .row = 7, .first_cell = 1, .end_cell = 9},
        {.options = 10, .row = 8, .first_cell = 2, .end_cell = 11},
        {.options = 11, .row = 9, .first_cell = 3, .end_cell = 13},
        {.options = 0, .row = 10, .first_cell = 4, .end_cell = 6},
        {.options = 0, .row = 11, .first_cell = 0, .end_cell = 16, .zero_tie = true},
        {.options = 0, .row = 0, .first_cell = 0, .end_cell = 16},
        {.options = 0, .row = 15, .first_cell = 0, .end_cell = 16},
        {.options = 8, .row = 15, .first_cell = 13, .end_cell = 16},
        {.options = 0, .row = 1, .first_cell = 5, .end_cell = 13},
        {.options = 2, .row = 12, .first_cell = 9, .end_cell = 16},
        {.options = 8, .row = 13, .first_cell = 0, .end_cell = 4},
    }};
    uint64_t hash = battle_step::FNV_OFFSET_BASIS<uint64_t>;
    for (const Span& span : SPANS) {
      std::array<float, SIZE * SIZE> depth = {};
      for (size_t index = 0; index < depth.size(); ++index) {
        depth[index] = ((index % 3 == 0) ? 0.03125F : 1.0F);
      }
      std::array<uint32_t, SIZE * SIZE> pixels = {};
      alignas(8) std::array<uint8_t, IMAGE_BYTES> image = {};
      std::memcpy(image.data(), &IMAGE_TYPE, sizeof(IMAGE_TYPE));
      std::memcpy(image.data() + IMAGE_STRIDE, &SIZE, sizeof(SIZE));
      const uint32_t* pixel_data = pixels.data();
      std::memcpy(image.data() + IMAGE_PIXELS, &pixel_data, sizeof(pixel_data));
      // The camera at (0.25, -0.125, 0.0625) looking along z through an unprojection that is the identity in x and y;
      // the plane z = 2.5 in front of it, tilted a little. With the tie the depth axis is zero and far is negative:
      // every corner's depth is -0, against the fold's start of +0.
      std::array<float, CAMERA_FLOATS> camera = {0.25F, -0.125F, 0.0625F, 0.11F, 0.23F, 0.37F};
      if (span.zero_tie) {
        camera[3] = camera[4] = camera[5] = 0.0F;
      }
      camera[CAMERA_MATRIX + 0] = 1.0F;                // x = ndc_x
      camera[CAMERA_MATRIX + 4 + 1] = 1.0F;            // y = ndc_y
      camera[CAMERA_MATRIX + 8 + 3] = 1.0F;            // z = 1
      camera[CAMERA_MATRIX + 12 + 0] = 0.015625F;      // w = 1 + ndc_x / 64
      camera[CAMERA_MATRIX + 12 + 3] = 1.0F;
      const std::array<float, 4> plane = {0.05F, -0.03F, 1.0F, -2.5F};
      alignas(8) std::array<uint8_t, VIEW_BYTES> view = {};
      const float far_plane = (span.zero_tie ? -8.0F : 8.0F);
      std::memcpy(view.data() + VIEW_FAR, &far_plane, sizeof(far_plane));
      std::memcpy(view.data() + VIEW_SIZE, &SIZE, sizeof(SIZE));
      const uint8_t* image_data = image.data();
      std::memcpy(view.data() + VIEW_IMAGE, &image_data, sizeof(image_data));
      const float* depth_data = depth.data();
      std::memcpy(view.data() + VIEW_DEPTH, &depth_data, sizeof(depth_data));
      const uint32_t colour = 0xff102030;
      EnterFrame frame = {.view = reinterpret_cast<uintptr_t>(view.data()),
                          .plane = reinterpret_cast<uintptr_t>(plane.data()),
                          .camera = reinterpret_cast<uintptr_t>(camera.data()),
                          .colour = reinterpret_cast<uintptr_t>(&colour),
                          .options = span.options,
                          .row = span.row,
                          .first_cell = span.first_cell,
                          .end_cell = span.end_cell};
      enter(&frame);
      hash = battle_step::Fnv1a(reinterpret_cast<const uint8_t*>(depth.data()), sizeof(depth), hash);
      hash = battle_step::Fnv1a(reinterpret_cast<const uint8_t*>(pixels.data()), sizeof(pixels), hash);
      hash = battle_step::Fnv1a(reinterpret_cast<const uint8_t*>(&frame.returned), sizeof(frame.returned), hash);
    }
    _mm_setcsr(mxcsr);
    return hash;
  };
  const uint64_t game_hash = check_spans();

  std::array<uint8_t, SITE_BYTES.size()> jump = {0xff, 0x25, 0, 0, 0, 0, 0x90};
  const auto displacement = static_cast<int32_t>(slot - (SITE + SITE_JUMP_END));
  std::memcpy(jump.data() + 2, &displacement, sizeof(displacement));
  api.patch(SITE, SITE_BYTES.data(), jump.data(), jump.size());
  if (!SiteHolds(jump)) {
    // A write the loader refused left the game's bytes: nothing points at the block. Else the block stays.
    if (SiteHolds(SITE_BYTES)) {
      api.log("renodx_attila64: line of sight lanes: the site %#x was not written, left out", SITE);
      VirtualFree(block, 0, MEM_RELEASE);
    } else {
      api.log("renodx_attila64: line of sight lanes: the site %#x holds neither the game's bytes nor ours after the "
              "write, left as it is",
              SITE);
    }
    return;
  }
  if (const uint64_t our_hash = check_spans(); our_hash != game_hash) {
    api.patch(SITE, jump.data(), SITE_BYTES.data(), SITE_BYTES.size());
    if (SiteHolds(SITE_BYTES)) {
      api.log("renodx_attila64: line of sight lanes: the placement check failed (%016llx, the game's code %016llx), "
              "the site's bytes put back",
              our_hash, game_hash);
      VirtualFree(block, 0, MEM_RELEASE);
      return;
    }
    // Our jump stays in the site: its slot to the site's own two branches, so the failed stub never runs again (the
    // game has not started: no thread is inside it).
    const char* outcome = "ERROR: THE FAILED STUB STAYS IN";
    if (WriteSlot(api, slot, reinterpret_cast<uintptr_t>(block) + SITE_ONLY_OFFSET)) {
      outcome = "the slot now leads to the game's own loop";
    }
    api.log("renodx_attila64: line of sight lanes: the placement check failed (%016llx, the game's code %016llx), "
            "the site's bytes could not be put back, %s",
            our_hash, game_hash, outcome);
    return;
  }
  *placement = {.block = block, .slot = slot, .written = jump, .in = true};
  // Where our code is, for a crash address or a profiler's samples (it is in no module).
  api.log("renodx_attila64: los stub at %p, %zu bytes, slot %#zx, site %#x", static_cast<void*>(block), stub.size(), slot,
          SITE);
}

// The game's start, with the site written: the held ranges once more. A range that changed after our write means
// the stub no longer computes what the game's code there computes, so the site's bytes go back if they are still
// ours (the stub's block stays: a thread may be inside it). Where the loader refuses that, the slot goes to the
// site's own two branches, as in Install: the game's own loop runs, changed or not. One line either way (and
// WriteSlot's own where the slot stays writable). A function of its own for the tests, as Install is.
inline void RecheckAtGameStart(const LoaderApi& api, Placement* placement) {
  const uint32_t differing = DifferingRanges();
  const bool site_ours = SiteHolds(placement->written);
  if (differing == 0 && site_ours) {
    api.log("renodx_attila64: line of sight lanes: in, game code unchanged");
    return;
  }
  if (differing == 0) {
    api.log("renodx_attila64: line of sight lanes: the site %#x changed after we wrote it", SITE);
  } else {
    const char* outcome = "are no longer ours, left";
    if (site_ours) {
      api.patch(SITE, placement->written.data(), SITE_BYTES.data(), SITE_BYTES.size());
      if (SiteHolds(SITE_BYTES)) {
        outcome = "put back";
      } else if (WriteSlot(api, placement->slot, reinterpret_cast<uintptr_t>(placement->block) + SITE_ONLY_OFFSET)) {
        outcome = "could not be put back, the slot now leads to the game's own loop";
      } else {
        outcome = "could not be put back, ERROR: THE STUB STAYS IN ON CHANGED GAME CODE";
      }
    }
    api.log("renodx_attila64: line of sight lanes: game code or data at %#x changed after our init (ranges %#x), the "
            "site's bytes %s",
            HELD[std::countr_zero(differing)].lo, differing, outcome);
  }
  placement->in = false;
}

}  // namespace twattila::attila64_plugin::los_lanes
