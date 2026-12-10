/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Wrong sprite rows' stubs, for the tests' own controls: each one a few bytes of game_code.hpp's SPRITE_ROWS_AVX2 or
// SPRITE_ROWS written over the placed stub at run time (game_code_test.exe -mutant <name>). A test that names a mutant
// must fail on it. Offsets from the stub's start, as assembled; `original` is what the stub holds there, checked
// before the write (a stub that moved must not take a mutant somewhere else).

#pragma once

#include <array>
#include <cstdint>

#include "../game_code.hpp"

namespace twattila::attila64_plugin::test {

struct SpriteMutant {
  const char* name = nullptr;
  game_code::StubForm form = game_code::STUB_FORM_SSE2;
  uint16_t offset = 0;
  uint8_t size = 0;
  std::array<uint8_t, 16> bytes = {};
  std::array<uint8_t, 16> original = {};
};

inline constexpr std::array<SpriteMutant, 14> SPRITE_MUTANTS = {{
    // The done way's vzeroupper -> nop.
    {.name = "MV-1", .form = game_code::STUB_FORM_AVX2, .offset = 0x294, .size = 3,
     .bytes = {0x0f, 0x1f, 0x00},
     .original = {0xc5, 0xf8, 0x77}},
    // The fallback way's vzeroupper -> nop.
    {.name = "MV-2", .form = game_code::STUB_FORM_AVX2, .offset = 0x29c, .size = 3,
     .bytes = {0x0f, 0x1f, 0x00},
     .original = {0xc5, 0xf8, 0x77}},
    // C_INF 0x7c00 -> 0x7bff.
    {.name = "MV-3", .form = game_code::STUB_FORM_AVX2, .offset = 0x2b8, .size = 4,
     .bytes = {0xff, 0x7b, 0x00, 0x00},
     .original = {0x00, 0x7c, 0x00, 0x00}},
    // Vpermq imm 0xd8 -> 0xe4.
    {.name = "MV-4", .form = game_code::STUB_FORM_AVX2, .offset = 0x278, .size = 6,
     .bytes = {0xc4, 0xe3, 0xfd, 0x00, 0xc0, 0xe4},
     .original = {0xc4, 0xe3, 0xfd, 0x00, 0xc0, 0xd8}},
    // C_TIE 0x33000400 -> 0x33000401.
    {.name = "MV-5", .form = game_code::STUB_FORM_AVX2, .offset = 0x2c0, .size = 4,
     .bytes = {0x01, 0x04, 0x00, 0x33},
     .original = {0x00, 0x04, 0x00, 0x33}},
    // C_DENORMAL 0x337fffff -> 0x33800000.
    {.name = "MV-6", .form = game_code::STUB_FORM_AVX2, .offset = 0x2c4, .size = 4,
     .bytes = {0x00, 0x00, 0x80, 0x33},
     .original = {0xff, 0xff, 0x7f, 0x33}},
    // C_ROUND 0x1fff -> 0x0fff.
    {.name = "MV-7", .form = game_code::STUB_FORM_AVX2, .offset = 0x2b0, .size = 4,
     .bytes = {0xff, 0x0f, 0x00, 0x00},
     .original = {0xff, 0x1f, 0x00, 0x00}},
    // Vmovq [rbx + 0x30] -> vmovd.
    {.name = "MV-8", .form = game_code::STUB_FORM_AVX2, .offset = 0x288, .size = 5,
     .bytes = {0xc5, 0xf9, 0x7e, 0x53, 0x30},
     .original = {0xc5, 0xf9, 0xd6, 0x53, 0x30}},
    // Lanes 0 and 1: sources swapped.
    {.name = "MV-9", .form = game_code::STUB_FORM_AVX2, .offset = 0xd0, .size = 12,
     .bytes = {0xc5, 0xf9, 0x6e, 0x44, 0x24, 0x34, 0xc5, 0xf9, 0x6e, 0x5c, 0x24, 0x38},
     .original = {0xc5, 0xf9, 0x6e, 0x44, 0x24, 0x38, 0xc5, 0xf9, 0x6e, 0x5c, 0x24, 0x34}},
    // Vpminud -> vpmaxud (lanes 0..7).
    {.name = "MV-10", .form = game_code::STUB_FORM_AVX2, .offset = 0x1db, .size = 5,
     .bytes = {0xc4, 0xc2, 0x5d, 0x3f, 0xe4},
     .original = {0xc4, 0xc2, 0x5d, 0x3b, 0xe4}},
    // The first product's factors swapped.
    {.name = "MV-11", .form = game_code::STUB_FORM_AVX2, .offset = 0x104, .size = 12,
     .bytes = {0xc5, 0xfa, 0x10, 0x5c, 0x24, 0x6c, 0xc5, 0xe2, 0x59, 0x5c, 0x24, 0x30},
     .original = {0xc5, 0xfa, 0x10, 0x5c, 0x24, 0x30, 0xc5, 0xe2, 0x59, 0x5c, 0x24, 0x6c}},
    // The second product's factors swapped.
    {.name = "MV-12", .form = game_code::STUB_FORM_AVX2, .offset = 0x124, .size = 12,
     .bytes = {0xc5, 0xfa, 0x10, 0x4c, 0x24, 0x2c, 0xc5, 0xf2, 0x59, 0x4c, 0x24, 0x6c},
     .original = {0xc5, 0xfa, 0x10, 0x4c, 0x24, 0x6c, 0xc5, 0xf2, 0x59, 0x4c, 0x24, 0x2c}},
    // The last block's flag OR as VEX.128 (clears lanes 4-7, 12-15 of the flags).
    {.name = "MV-13", .form = game_code::STUB_FORM_AVX2, .offset = 0x25a, .size = 4,
     .bytes = {0xc5, 0xc1, 0xeb, 0xfb},
     .original = {0xc5, 0xc5, 0xeb, 0xfb}},
    // SSE2 stub: 0x33000400 x 4 -> 0x33000401.
    {.name = "MS-1", .form = game_code::STUB_FORM_SSE2, .offset = 0x4fb, .size = 16,
     .bytes = {0x01, 0x04, 0x00, 0x33, 0x01, 0x04, 0x00, 0x33, 0x01, 0x04, 0x00, 0x33, 0x01, 0x04, 0x00, 0x33},
     .original = {0x00, 0x04, 0x00, 0x33, 0x00, 0x04, 0x00, 0x33, 0x00, 0x04, 0x00, 0x33, 0x00, 0x04, 0x00, 0x33}},
}};

}  // namespace twattila::attila64_plugin::test
