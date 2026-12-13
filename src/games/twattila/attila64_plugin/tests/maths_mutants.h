/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Wrong maths kernels, for the tests' own controls: each one a few bytes of game_code.hpp's MATHS_KERNELS written over
// a placed block at run time (game_code_test.exe -mutant <name>, and the check runs outside the repository). A test
// that names a mutant must fail on it. Offsets from the block's start, as assembled with the block; `original` is what
// the block holds there, checked before the write (a block that moved must not take a mutant somewhere else).
// M1 changes a float at so few inputs that no case of game_code_test finds it (its -mutant run passes): only the
// check runs over all 2^32 inputs of a form kill it.

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

#include "../game_code.hpp"

namespace twattila::attila64_plugin::test {

struct MathsMutant {
  const char* name = nullptr;
  uint16_t offset = 0;
  uint8_t size = 0;
  std::array<uint8_t, 16> bytes = {};
  std::array<uint8_t, 16> original = {};
};

inline constexpr std::array<MathsMutant, 13> MATHS_MUTANTS = {{
    // The atan rational's numerator coefficient of r^2 x (1 + 2^-40).
    {.name = "M1", .offset = 0xa28, .size = 8, .bytes = {0x43, 0x60, 0xf9, 0x98, 0x06, 0x0e, 0x04, 0x40},
     .original = {0x35, 0x4c, 0xf9, 0x98, 0x06, 0x0e, 0x04, 0x40}},
    // The Ziv leaf: the lower midpoint at every F = 2^k uses the full spacing (test eax, 0x7fffff).
    {.name = "M2", .offset = 0x8fb, .size = 5, .bytes = {0xa9, 0xff, 0xff, 0x7f, 0x00},
     .original = {0x3d, 0x00, 0x00, 0x80, 0x00}},
    // The Ziv leaf: E halved.
    {.name = "M2b", .offset = 0xa10, .size = 8, .bytes = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x3d},
     .original = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0x3d}},
    // The sincos FP gate without the x87 RC bits.
    {.name = "M3", .offset = 0x501, .size = 5, .bytes = {0x25, 0x3f, 0x00, 0x00, 0x00},
     .original = {0x25, 0x3f, 0x0c, 0x00, 0x00}},
    // The zero table: atan2(+-0, x < 0) = +-0.
    {.name = "M4", .offset = 0x2bf, .size = 5, .bytes = {0xb8, 0x00, 0x00, 0x00, 0x00},
     .original = {0xb8, 0xdb, 0x0f, 0x49, 0x40}},
    // The sincos stores swapped.
    {.name = "M5", .offset = 0x736, .size = 6, .bytes = {0x45, 0x89, 0x1a, 0x41, 0x89, 0x01},
     .original = {0x45, 0x89, 0x19, 0x41, 0x89, 0x02}},
    // The Cody-Waite C2 term dropped.
    {.name = "M6", .offset = 0x587, .size = 4, .bytes = {0x0f, 0x1f, 0x40, 0x00},
     .original = {0xf2, 0x0f, 0x5c, 0xf0}},
    // The denormal-result gate (r < 2^-125) dropped.
    {.name = "M9", .offset = 0x271, .size = 2, .bytes = {0x66, 0x90},
     .original = {0x72, 0x6c}},
    // A nonzero denormal input into the sincos fast path (lea ecx, [rax - 1]; cmp ecx, 0x42ffffff).
    {.name = "M10",
     .offset = 0x531,
     .size = 12,
     .bytes = {0x8d, 0x88, 0xff, 0xff, 0xff, 0xff, 0x81, 0xf9, 0xff, 0xff, 0xff, 0x42},
     .original = {0x8d, 0x88, 0x00, 0x00, 0x80, 0xff, 0x81, 0xf9, 0x00, 0x00, 0x80, 0x42}},
    // The restore of xmm5 dropped.
    {.name = "M11", .offset = 0x97f, .size = 5, .bytes = {0x0f, 0x1f, 0x44, 0x00, 0x00},
     .original = {0x0f, 0x10, 0x6c, 0x24, 0x50}},
    // Atan2: the save of r11 lands 16 bytes higher, in the game's frame.
    {.name = "M12", .offset = 0x38, .size = 8, .bytes = {0x4c, 0x89, 0x9c, 0x24, 0xd0, 0x00, 0x00, 0x00},
     .original = {0x4c, 0x89, 0x9c, 0x24, 0xc0, 0x00, 0x00, 0x00}},
    // Atan_i16 without the check of its int16.
    {.name = "M13", .offset = 0x3d6, .size = 2, .bytes = {0x66, 0x90},
     .original = {0x75, 0x2a}},
    // The atan rational's numerator without its r^8 group (the add of it a 4-byte nop).
    {.name = "M14", .offset = 0xbb0, .size = 4, .bytes = {0x0f, 0x1f, 0x40, 0x00},
     .original = {0xf2, 0x0f, 0x58, 0xd7}},
}};

// Wrong lrint kernels and wrong edits of the atan2 core (the form atan2_lrint), the same way, over a block placed
// with the edits (game_code.hpp KERNEL_BLOCK_LRINT); offsets from the lrint kernel's start, in the block behind
// LRINT_BASE. Each one's own check must fail on it: the check runs over all 2^32 inputs (outside the repository)
// for all of them but M1546-2 and M1546-18, which game_code_test's state and latch cases kill.
inline constexpr std::array<MathsMutant, 17> LRINT_MUTANTS = [] {
  std::array<MathsMutant, 17> mutants = {{
      // cvttss2si in the fast store: chopped, not rounded to nearest.
      {.name = "M1546-1", .offset = 0x123, .size = 1, .bytes = {0x2c}, .original = {0x2d}},
      // The fast store leaves the frame's saved xmm0 alone: the caller's old xmm0 comes back.
      {.name = "M1546-2", .offset = 0x128, .size = 4, .bytes = {0x0f, 0x1f, 0x40, 0x00},
       .original = {0x0f, 0x11, 0x04, 0x24}},
      // The slots swapped: the product to [x], the int to [y].
      {.name = "M1546-3",
       .offset = 0x11c,
       .size = 12,
       .bytes = {0xf3, 0x41, 0x0f, 0x11, 0x01, 0xf3, 0x0f, 0x2d, 0xc0, 0x41, 0x89, 0x00},
       .original = {0xf3, 0x41, 0x0f, 0x11, 0x00, 0xf3, 0x0f, 0x2d, 0xc0, 0x41, 0x89, 0x01}},
      // The fast store's scale read 4 bytes on (another float of the game's).
      {.name = "M1546-4a", .offset = 0x118, .size = 1, .bytes = {0x60}, .original = {0x5c}},
      // The fallback tail's scale read 4 bytes on.
      {.name = "M1546-4b", .offset = 0x143, .size = 1, .bytes = {0x60}, .original = {0x5c}},
      // F stored to [y], not the product (mov dword ptr [r8], eax; 2-byte nop).
      {.name = "M1546-5", .offset = 0x11c, .size = 5, .bytes = {0x41, 0x89, 0x00, 0x66, 0x90},
       .original = {0xf3, 0x41, 0x0f, 0x11, 0x00}},
      // The fallback dispatch never takes the tail.
      {.name = "M1546-6", .offset = 0x104, .size = 6, .bytes = {0x66, 0x0f, 0x1f, 0x44, 0x00, 0x00},
       .original = {0x0f, 0x84, 0x2f, 0x00, 0x00, 0x00}},
      // The fallback's tail converts with the fast store's cvtss2si (jmp to it; nop) where the game's fld and fistp
      // stood.
      {.name = "M1546-7", .offset = 0x14c, .size = 6, .bytes = {0xe9, 0xd0, 0xff, 0xff, 0xff, 0x90},
       .original = {0x41, 0xd9, 0x00, 0x41, 0xdb, 0x19}},
      // The lrint entry's FP gate without MXCSR's rounding bits.
      {.name = "M1546-8", .offset = 0x0cb, .size = 1, .bytes = {0x1f}, .original = {0x7f}},
      // The store dispatch never takes the fast store.
      {.name = "M1546-9", .offset = 0x0e6, .size = 6, .bytes = {0x66, 0x0f, 0x1f, 0x44, 0x00, 0x00},
       .original = {0x0f, 0x84, 0x23, 0x00, 0x00, 0x00}},
      // The lrint entry's FP gate without the x87 rounding bits.
      {.name = "M1546-10", .offset = 0x0b6, .size = 1, .bytes = {0x00}, .original = {0x0c}},
      // The store dispatch takes atan2's mark for this form's.
      {.name = "M1546-13", .offset = 0x0e5, .size = 1, .bytes = {8 + FORM_ATAN2}, .original = {game_code::LRINT_MARK}},
      // The fallback dispatch takes atan_i16's mark for this form's.
      {.name = "M1546-14", .offset = 0x103, .size = 1, .bytes = {8 + FORM_ATAN_I16}, .original = {game_code::LRINT_MARK}},
      // The store dispatch takes atan_i16's mark for this form's.
      {.name = "M1546-15", .offset = 0x0e5, .size = 1, .bytes = {8 + FORM_ATAN_I16}, .original = {game_code::LRINT_MARK}},
      // The store dispatch's other arm stores nothing.
      {.name = "M1546-16", .offset = 0x0ec, .size = 3, .bytes = {0x0f, 0x1f, 0x00}, .original = {0x41, 0x89, 0x00}},
      // The fallback dispatch's arms swapped (jne).
      {.name = "M1546-17", .offset = 0x105, .size = 1, .bytes = {0x85}, .original = {0x84}},
      // The lrint entry leaves atan2's mark.
      {.name = "M1546-18", .offset = game_code::ATAN2_MARK_FIELD, .size = 1, .bytes = {8 + FORM_ATAN2},
       .original = {game_code::LRINT_MARK}},
  }};
  for (MathsMutant& mutant : mutants) {
    mutant.offset += game_code::LRINT_BASE;
  }
  return mutants;
}();
static_assert(std::ranges::all_of(LRINT_MUTANTS, [](const MathsMutant& mutant) {
  return std::equal(mutant.original.begin(), mutant.original.begin() + mutant.size,
                    game_code::KERNEL_BLOCK_LRINT.begin() + mutant.offset);
}), "each lrint mutant's original is the placed block's bytes at its offset");

}  // namespace twattila::attila64_plugin::test
