/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "battle_step.hpp"
#include "effect_calls.hpp"
#include "loader_api.h"
#include "patcher.hpp"
#include "sites.h"

// The random numbers of the effects' particles, each thread its own: a part of the particle add (effect_calls.hpp
// ParticleAddWithoutLock), with a test key of its own (plugin_block.h INI_PARTICLE_NUMBERS).
//
// The game draws them all from one 32-bit word, a linear congruential generator that every thread reads and writes back
// without a lock. Threads that meet there get the same numbers [measured: with the add's lock gone about half of a
// volley's particles share theirs with another one], and wait for the word's cache line.
// Here each thread draws from blocks of BLOCK_NUMBERS consecutive numbers of one sequence of the same generator, each
// block handed out once: block splitting (P. L'Ecuyer, D. Munger, B. Oreshkin, R. Simard, "Random numbers for parallel
// computers: Requirements and methods, with emphasis on GPUs", Mathematics and Computers in Simulation 135, 2017). All
// threads together so draw what one thread would, no number twice before the generator's own period of 2^32 ends, and two
// blocks are on the whole no more alike than chance makes them [measured, up to 4,096 blocks apart; from 2^18 on they are].
//
// The game's draws that new particles take while the update runs on several threads are two: three numbers at once
// (DrawThree), and the piece of an effect's shape with a place on it, which the compiler wrote into its one function
// (PieceNumbers). They say where a particle starts, and one number of its row. The word itself stays the game's for what
// else draws from it: the wind, and new effects' and emitters' start values, on the main thread or on the one whose
// particle starts the effect. The battle itself and a replay read none of it.
//
// An emitter has numbers of its own as well (its particles' life, direction and speed): the same generator, from where the
// word stands when it is made. In the game the particles' draws carry the word on from frame to frame; here only the few
// other draws would, and emitters made one after the other would run through the same numbers a few places apart. So each
// walk over the effects (hooks.hpp EffectWalkEntry) puts the word in front of WALK_BLOCKS blocks that are the walk's own.
namespace twattila::attila64_plugin::effect_random {

inline constexpr uintptr_t GAME_WORD = 0x5261150;
// The game's generator: word x MULTIPLIER + INCREMENT is the next word, its upper half / NUMBER_RANGE the number.
inline constexpr uint32_t MULTIPLIER = 0x343fd;
inline constexpr uint32_t INCREMENT = 0x269ec3;
inline constexpr float NUMBER_RANGE = 65535.f;
inline constexpr uint32_t GAME_START = 0x11333;  // the word when a scene's effects are made

// Several steps of the generator in one: word x multiplier + increment.
struct Stride {
  uint32_t multiplier = 1;
  uint32_t increment = 0;
  [[nodiscard]] constexpr uint32_t From(uint32_t word) const { return (word * multiplier) + increment; }
};
// F. B. Brown, "Random Number Generation with Arbitrary Strides", Transactions of the American Nuclear Society 71, 1994.
[[nodiscard]] constexpr Stride StrideOf(uint32_t steps) {
  Stride stride;
  for (Stride power = {.multiplier = MULTIPLIER, .increment = INCREMENT}; steps != 0; steps >>= 1) {
    if ((steps & 1) != 0) {
      stride = {.multiplier = stride.multiplier * power.multiplier, .increment = power.From(stride.increment)};
    }
    power = {.multiplier = power.multiplier * power.multiplier, .increment = power.From(power.increment)};
  }
  return stride;
}
// How many steps lead from one word to another: 2^n of them change bit n and none below it.
[[nodiscard]] constexpr uint32_t StepsBetween(uint32_t from, uint32_t to) {
  uint32_t steps = 0;
  Stride power = {.multiplier = MULTIPLIER, .increment = INCREMENT};
  for (uint32_t bit = 1; bit != 0; bit <<= 1) {
    if (((from ^ to) & bit) != 0) {
      from = power.From(from);
      steps |= bit;
    }
    power = {.multiplier = power.multiplier * power.multiplier, .increment = power.From(power.increment)};
  }
  return steps;
}

inline constexpr uint32_t BLOCK_NUMBERS = 4096;
// Threads meet where the blocks are handed out: a small block would bring the wait for that cache line back.
static_assert(BLOCK_NUMBERS >= 4096);
// A shape's piece takes one number, again while it falls into the last incomplete run of the pieces, then two for the
// place on it: this many are set aside, so that a thread's next draw starts behind them. More in a row than that (below
// one in 10,000 for the worst number of pieces, else never) are drawn again by the next one.
inline constexpr uint32_t PIECE_NUMBERS = 16;
static_assert(BLOCK_NUMBERS % PIECE_NUMBERS == 0);
// The blocks of a walk: with up to BLOCK_NUMBERS draws from the game's word behind it, two walks' emitters start more than
// BLOCK_NUMBERS steps apart.
inline constexpr uint32_t WALK_BLOCKS = 2;
// The first block: far from both sides of where the game's word starts a battle (2^32 / the golden ratio).
inline constexpr uint32_t FIRST_BLOCK = StrideOf(0x9e3779b9).From(GAME_START);
static_assert(StepsBetween(GAME_START, FIRST_BLOCK) >= 1u << 30 && StepsBetween(FIRST_BLOCK, GAME_START) >= 1u << 30);

// The word in front of the next block nobody has.
alignas(64) static std::atomic<uint32_t> next_block = FIRST_BLOCK;
// The word in front of the next `BLOCKS` blocks, from then on the caller's alone.
template <uint32_t BLOCKS>
[[nodiscard]] static uint32_t NextBlocks() noexcept {
  static constexpr Stride OVER = StrideOf(BLOCKS * BLOCK_NUMBERS);
  // Relaxed: the word only hands out blocks, nothing is published with it.
  uint32_t first = next_block.load(std::memory_order_relaxed);
  while (!next_block.compare_exchange_weak(first, OVER.From(first), std::memory_order_relaxed)) {
  }
  return first;
}
// A thread's word, and how many numbers of its block are left behind it.
struct ThreadNumbers {
  uint32_t word = 0;
  uint32_t left = 0;
};
static thread_local ThreadNumbers thread_numbers;
// Set at the game's start with the particle add; until then, and without it, both draws take the game's word and no walk
// moves it.
static std::atomic<bool> own_numbers = false;

// The word in front of `COUNT` numbers for the calling thread.
template <uint32_t COUNT>
[[nodiscard]] static uint32_t Take() noexcept {
  static constexpr Stride OVER = StrideOf(COUNT);
  if (!own_numbers.load(std::memory_order_relaxed)) {
    auto& game_word = *reinterpret_cast<uint32_t*>(GAME_WORD);
    const uint32_t word = game_word;
    game_word = OVER.From(word);
    return word;
  }
  ThreadNumbers& own = thread_numbers;
  if (own.left < COUNT) {
    own = {.word = NextBlocks<1>(), .left = BLOCK_NUMBERS};
  }
  const uint32_t word = own.word;
  own.word = OVER.From(word);
  own.left -= COUNT;
  return word;
}

// The game's draw of three numbers from 0 to 1, whole.
static ATTILA64_GAME_CALL float* DrawThree(float* out) noexcept {
  uint32_t word = Take<3>();
  for (size_t index = 0; index < 3; ++index) {
    word = (word * MULTIPLIER) + INCREMENT;
    out[index] = static_cast<float>(static_cast<int32_t>(word >> 16)) / NUMBER_RANGE;
  }
  return out;
}

// In place of the first `imul ecx, [the word], MULTIPLIER` of a shape's piece: the product, from which the game's own
// code goes on in ecx. A function of Windows' convention, called from the game's: it keeps rdi, rsi and everything the
// game's function holds across a call; rax, rcx, rdx, r8 to r11 and xmm0 to xmm5 hold nothing there, and neither do the 32
// bytes on top of the game's stack that this convention lets a called function write.
static uint32_t PieceNumbers() noexcept { return Take<PIECE_NUMBERS>() * MULTIPLIER; }

// What a patch jumps or calls to, by its rel32 behind its first byte.
enum JumpTo : uint8_t { JUMP_NONE, JUMP_DRAW_THREE, JUMP_PIECE_NUMBERS };
struct Patch {
  Site site;
  std::array<uint8_t, SITE_MAX_LENGTH> bytes = {};
  JumpTo jump = JUMP_NONE;
};
// In this order: with the calls in and a store not, the word only gets values nobody needs.
inline constexpr std::array<Patch, 5> PATCHES = {{
    // The draw of three numbers, its entry: jmp DrawThree. The rest of the function is dead then.
    {.site = {.address = 0x32fe730,
              .length = 5,
              .row = ROW_PARALLEL_EFFECTS,
              .kind = SITE_PATCH,
              .window = {0xfc, 0xb0, 0x10, 0xfd, 0x66, 0x66, 0x66, 0x2e, 0x0f, 0x1f, 0x84, 0x00,
                        0x00, 0x00, 0x00, 0x00, 0x69, 0x05, 0x16, 0x2a, 0xf6, 0x01, 0xfd, 0x43,
                        0x03, 0x00, 0x05, 0xc3, 0x9e, 0x26, 0x00, 0x69, 0xc8, 0xfd, 0x43, 0x03,
                        0x00}},
     .bytes = {0xe9},
     .jump = JUMP_DRAW_THREE},
    // The first draw of a shape's piece, `imul ecx, [the word], MULTIPLIER`: call PieceNumbers; mov ecx, eax; nop.
    {.site = {.address = 0x349b977,
              .length = 10,
              .row = ROW_PARALLEL_EFFECTS,
              .kind = SITE_PATCH,
              .window = {0x00, 0x00, 0x48, 0x83, 0xc0, 0x04, 0x8b, 0x18, 0x85, 0xdb, 0x0f, 0x84,
                        0xaa, 0x00, 0x00, 0x00, 0x69, 0x0d, 0xcf, 0x57, 0xdc, 0x01, 0xfd, 0x43,
                        0x03, 0x00, 0x81, 0xc1, 0xc3, 0x9e, 0x26, 0x00, 0x89, 0x0d, 0xc3, 0x57,
                        0xdc, 0x01, 0xb8, 0xff, 0xff, 0x00}},
     .bytes = {0xe8, 0x00, 0x00, 0x00, 0x00, 0x89, 0xc1, 0x0f, 0x1f, 0x00},
     .jump = JUMP_PIECE_NUMBERS},
    // Its three stores of the word: a nop each.
    {.site = {.address = 0x349b987,
              .length = 6,
              .row = ROW_PARALLEL_EFFECTS,
              .kind = SITE_PATCH,
              .window = {0x69, 0x0d, 0xcf, 0x57, 0xdc, 0x01, 0xfd, 0x43, 0x03, 0x00, 0x81, 0xc1,
                        0xc3, 0x9e, 0x26, 0x00, 0x89, 0x0d, 0xc3, 0x57, 0xdc, 0x01, 0xb8, 0xff,
                        0xff, 0x00, 0x00, 0x31, 0xd2, 0xf7, 0xf3, 0x89, 0xc8, 0xc1, 0xe8, 0x10,
                        0x39, 0xd0}},
     .bytes = {0x66, 0x0f, 0x1f, 0x44, 0x00, 0x00},
     .jump = JUMP_NONE},
    {.site = {.address = 0x349b9c8,
              .length = 6,
              .row = ROW_PARALLEL_EFFECTS,
              .kind = SITE_PATCH,
              .window = {0xc3, 0x9e, 0x26, 0x00, 0x89, 0xc8, 0xc1, 0xe8, 0x10, 0x39, 0xd0, 0x76,
                        0xeb, 0x49, 0x89, 0xe8, 0x89, 0x0d, 0x82, 0x57, 0xdc, 0x01, 0x31, 0xd2,
                        0xf7, 0xf3, 0x48, 0x83, 0xbf, 0xf0, 0x00, 0x00, 0x00, 0x00, 0x74, 0x1e,
                        0x89, 0xd0}},
     .bytes = {0x66, 0x0f, 0x1f, 0x44, 0x00, 0x00},
     .jump = JUMP_NONE},
    {.site = {.address = 0x349bae0,
              .length = 6,
              .row = ROW_PARALLEL_EFFECTS,
              .kind = SITE_PATCH,
              .window = {0x05, 0x1f, 0x9e, 0x2e, 0x00, 0xf3, 0x41, 0x0f, 0x5e, 0xc8, 0x81, 0xc1,
                        0xc3, 0x9e, 0x26, 0x00, 0x89, 0x0d, 0x6a, 0x56, 0xdc, 0x01, 0xc1, 0xe9,
                        0x10, 0xf3, 0x0f, 0x2a, 0xf1, 0xf3, 0x41, 0x0f, 0x5e, 0xf0, 0x0f, 0x28,
                        0xf9, 0xf3}},
     .bytes = {0x66, 0x0f, 0x1f, 0x44, 0x00, 0x00},
     .jump = JUMP_NONE},
}};
// The rest of the draw of three; and the shape's function from its entry, by the way to a piece, to its last draw: what its
// registers and its stack hold at the patches.
inline constexpr std::array<battle_step::CodeRange, 7> CODE_RANGES = {{
    {.address = 0x32fe735, .length = 0x62, .hash = 0xb5c63a302bf3fec1},
    {.address = 0x349b890, .length = 0x84, .hash = 0xb94b5db189c4708},
    {.address = 0x349b962, .length = 0x15, .hash = 0x434e8054cfaf739e},
    {.address = 0x349b981, .length = 0x6, .hash = 0xd12aaee0fb2e540},
    {.address = 0x349b98d, .length = 0x3b, .hash = 0xcaab05f9d2f890ed},
    {.address = 0x349b9ce, .length = 0x112, .hash = 0x59d99fbc876db800},
    {.address = 0x349bae6, .length = 0xc, .hash = 0xcaedf9786cd5cb95},
}};
inline constexpr char CODE_LINE[] = "renodx_attila64: effect calls: particle numbers: game code differs (%#x+%#x)";

// Every patch or none: a refused one takes the ones before it out again.
[[nodiscard]] inline Refusal Install(const LoaderApi& near_api, const LoaderApi& api,
                                     std::array<AppliedSite, PATCHES.size()>* applied) {
  for (const Patch& patch : PATCHES) {
    if (const Refusal refusal = CheckSite(patch.site, FOREIGN).refusal; refusal != REFUSAL_NONE) return refusal;
  }
  if (!battle_step::CheckCodeRanges(CODE_RANGES, {}, CODE_LINE, api)) return REFUSAL_DIFFERS;
  Refusal refusal = REFUSAL_NONE;
  for (size_t index = 0; index < PATCHES.size() && refusal == REFUSAL_NONE; ++index) {
    const Patch& patch = PATCHES[index];
    std::array<uint8_t, SITE_MAX_LENGTH> bytes = patch.bytes;
    if (patch.jump != JUMP_NONE) {
      uint8_t* jump = nullptr;
      refusal = effect_calls::PlaceJump(near_api, "particle numbers",
                                        ((patch.jump == JUMP_DRAW_THREE) ? reinterpret_cast<uintptr_t>(&DrawThree)
                                                                         : reinterpret_cast<uintptr_t>(&PieceNumbers)),
                                        patch.site.address, &jump);
      if (refusal != REFUSAL_NONE) break;
      const auto displacement = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(jump)
                                                      - (uintptr_t{patch.site.address} + trampoline::JUMP_BYTES));
      std::memcpy(bytes.data() + 1, &displacement, sizeof(displacement));
    }
    refusal = ApplyPatch(api, patch.site, bytes.data(), &(*applied)[index]);
  }
  if (refusal != REFUSAL_NONE) {
    for (size_t index = PATCHES.size(); index-- != 0;) {
      if ((*applied)[index].applied && !RevertPatch(api, PATCHES[index].site, &(*applied)[index])) {
        api.log("renodx_attila64: effect calls: particle numbers: site %#x stays ours", PATCHES[index].site.address);
      }
    }
  }
  return refusal;
}

}  // namespace twattila::attila64_plugin::effect_random
