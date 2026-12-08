/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Wrong maths kernels, for the tests' own controls: each one a few bytes of game_code.hpp's MATHS_KERNELS written over
// a placed block at run time (game_code_test.exe -mutant <name>, and the check runs outside the repository). A test
// that names a mutant must fail on it. Offsets from the block's start, as assembled with the block.

#pragma once

#include <array>
#include <cstdint>

namespace twattila::attila64_plugin::test {

struct MathsMutant {
  const char* name = nullptr;
  uint16_t offset = 0;
  uint8_t size = 0;
  std::array<uint8_t, 16> bytes = {};
};

inline constexpr std::array<MathsMutant, 12> MATHS_MUTANTS = {{
    // The atan coefficient of t^3 x (1 + 2^-20).
    {.name = "M1", .offset = 0x8f8, .size = 8, .bytes = {0xab, 0xaa, 0xaa, 0xaa, 0x56, 0x55, 0xd5, 0xbf}},
    // The Ziv leaf: the lower midpoint at every F = 2^k uses the full spacing (test eax, 0x7fffff).
    {.name = "M2", .offset = 0x7bb, .size = 5, .bytes = {0xa9, 0xff, 0xff, 0x7f, 0x00}},
    // The Ziv leaf: E halved.
    {.name = "M2b", .offset = 0x8d0, .size = 8, .bytes = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x3d}},
    // The sincos FP gate without the x87 RC bits.
    {.name = "M3", .offset = 0x4f9, .size = 5, .bytes = {0x25, 0x3f, 0x00, 0x00, 0x00}},
    // The zero table: atan2(+-0, x < 0) = +-0.
    {.name = "M4", .offset = 0x2bf, .size = 5, .bytes = {0xb8, 0x00, 0x00, 0x00, 0x00}},
    // The sincos stores swapped.
    {.name = "M5", .offset = 0x724, .size = 6, .bytes = {0x45, 0x89, 0x1a, 0x41, 0x89, 0x01}},
    // The Cody-Waite C2 term dropped.
    {.name = "M6", .offset = 0x57f, .size = 4, .bytes = {0x0f, 0x1f, 0x40, 0x00}},
    // The denormal-result gate (r < 2^-125) dropped.
    {.name = "M9", .offset = 0x271, .size = 2, .bytes = {0x66, 0x90}},
    // A nonzero denormal input into the sincos fast path (lea ecx, [rax - 1]; cmp ecx, 0x42ffffff).
    {.name = "M10", .offset = 0x529, .size = 12, .bytes = {0x8d, 0x88, 0xff, 0xff, 0xff, 0xff, 0x81, 0xf9, 0xff, 0xff, 0xff, 0x42}},
    // The restore of xmm5 dropped.
    {.name = "M11", .offset = 0x83f, .size = 5, .bytes = {0x0f, 0x1f, 0x44, 0x00, 0x00}},
    // Atan2: the save of r11 lands 16 bytes higher, in the game's frame.
    {.name = "M12", .offset = 0x38, .size = 8, .bytes = {0x4c, 0x89, 0x9c, 0x24, 0xd0, 0x00, 0x00, 0x00}},
    // Atan_i16 without the check of its int16.
    {.name = "M13", .offset = 0x3d6, .size = 2, .bytes = {0x66, 0x90}},
}};

}  // namespace twattila::attila64_plugin::test
