/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

// Where a soldier's own data lies, for the made-up soldiers of draw_walk_test.cpp and draw_walk_bench.cpp, and the game's
// instructions that say so. A wrong offset here would make the stub, the test and the bench agree on it: both programs
// refuse to run unless the game's file has it too.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace twattila::attila64_plugin::test {

inline constexpr uint32_t OBJECT_BODY = 0x10;     // the pointer to his body
inline constexpr uint32_t OBJECT_RECORD = 0x20;   // the pointer to his own record of the last draw
inline constexpr uint32_t OBJECT_MODEL = 0x110;   // the pointer to his model's record
inline constexpr uint32_t BODY_READ = 0x2f0;      // what the draw function reads of the body
inline constexpr uint32_t RECORD_MODE = 0x11c;    // 2 seen, 0x40 as a sprite
inline constexpr uint32_t MODEL_LIST = 0x10;      // the pointer to the soldier's slots
inline constexpr uint32_t MODEL_DEFINITION = 0x18;

// An instruction of the game: its bytes up to its distance, and the distance, one byte's or four bytes'.
struct LayoutProof {
  uint32_t address;
  uint8_t opcode_bytes;
  std::array<uint8_t, 4> opcode;
  uint8_t distance_bytes;
  uint32_t distance;
};
inline constexpr std::array<LayoutProof, 13> LAYOUT_PROOFS = {{
    // the constructor keeps the body, the record's address and the model's record
    {0xa75684, 3, {0x49, 0x89, 0x56}, 1, OBJECT_BODY},
    {0xa75af3, 3, {0x49, 0x89, 0x46}, 1, OBJECT_RECORD},
    {0xa761f5, 3, {0x49, 0x89, 0xae}, 4, OBJECT_MODEL},
    // the draw function hands the body to a getter (a call of 0x77da10)
    {0xa4ff12, 3, {0x48, 0x8b, 0x7b}, 1, OBJECT_BODY},
    {0xa4ff16, 1, {0xe8}, 4, static_cast<uint32_t>(0x77da10 - 0xa4ff1b)},
    {0x77da10, 3, {0x48, 0x8b, 0x87}, 4, BODY_READ},
    // the draw function's other reads of the object and the record
    {0xa4fe08, 3, {0x41, 0x8a, 0x85}, 4, RECORD_MODE},
    {0xa502f8, 3, {0x48, 0x8b, 0x93}, 4, 0xf0},
    {0xa5074a, 3, {0x49, 0x8b, 0x86}, 4, 0x138},
    {0xa5075a, 4, {0x41, 0x0f, 0xb7, 0x96}, 4, 0x2a8},
    // the model's record
    {0x33e6542, 3, {0x48, 0x8b, 0x46}, 1, MODEL_LIST},
    {0x33e612b, 3, {0x4c, 0x8b, 0x76}, 1, MODEL_DEFINITION},
    {0x33e647a, 2, {0x8b, 0x40}, 1, 0xc},
}};

// Whether the mapped game file has the layout above.
inline bool HasGameLayout() {
  return std::ranges::all_of(LAYOUT_PROOFS, [](const LayoutProof& proof) {
    const auto* const code = reinterpret_cast<const uint8_t*>(uintptr_t{proof.address});
    return std::memcmp(code, proof.opcode.data(), proof.opcode_bytes) == 0
           && std::memcmp(code + proof.opcode_bytes, &proof.distance, proof.distance_bytes) == 0;
  });
}

}  // namespace twattila::attila64_plugin::test
