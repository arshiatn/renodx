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
#include <limits>
#include <span>
#include <utility>

#include "battle_step.hpp"
#include "loader_api.h"
#include "patcher.hpp"
#include "sites.h"

// The pose multiply: before a soldier's bones go into the animation texture, the game multiplies each bone matrix of
// the pose, in place, by the bone's matrix of the bind pose (3 rows of 4 floats each), one float and shuffle at a time,
// about 125 instructions a bone. The function here makes the same products and sums eight and four lanes at a time.
// The same bits for every input, because each lane runs the game's own single-precision operations with the game's
// grouping:
//   x, y, z: (pose0 * bind0 + pose1 * bind1) + pose2 * bind2
//   w:       ((pose0 * bind0 + pose1 * bind1) + pose2 * bind2) + pose3
// - no fused multiply-add (the target below has none), and nothing is added to x, y and z where the game adds nothing
//   (their sum with the pose's column is made and thrown away: x + 0 would lose the sign of -0);
// - IEEE 754 addition and multiplication commute but for one thing: of two NaN operands an SSE instruction returns the
//   first, and the game's operand order differs from lane to lane. A result that is no NaN had no NaN operand, so a
//   bone with a NaN in its result is left to the game's own function, before anything of it is stored;
// - the thrown-away sums can raise a floating-point exception the game would not, so a thread with one unmasked runs
//   the game's function (los_lanes.hpp has the same rule). MXCSR's status bits may hold more than the game's would.
// The game's function starts with a 4-byte compare and a relative jump, which an entry hook cannot move, so it stays
// as it is and its one call (CALL_SITE) leads here, through a jump near the game.
// Like the line-of-sight lanes, the call is no entry of sites.h SITES: Install runs after the game code row is final,
// stands on its own ranges and, whatever it finds, leaves every row as it was.
namespace twattila::attila64_plugin::pose_multiply {

inline constexpr uint32_t FUNCTION = 0x3051870;
inline constexpr uint32_t FUNCTION_BYTES = 0x289;
inline constexpr uint32_t CALL_SITE = 0x3417683;
inline constexpr std::array<uint8_t, 5> CALL_BYTES = {0xe8, 0xe8, 0xa1, 0xc3, 0xff};
// The game's function, then its caller in front of the call and behind it.
inline constexpr std::array<battle_step::CodeRange, 3> CODE_RANGES = {{
    {.address = FUNCTION, .length = FUNCTION_BYTES, .hash = 0xdadda0f3c00cc227},
    {.address = 0x34175e0, .length = 0xa3, .hash = 0xe0252e99b1b49540},
    {.address = 0x3417688, .length = 0x96, .hash = 0x79ef50a9afded45e},
}};
// One whole string in the DLL file for every check (battle_step.hpp CheckCodeRanges: two conversions).
inline constexpr char CODE_LINE[] = "renodx_attila64: pose multiply: game code differs (%#x+%#x)";
[[nodiscard]] constexpr bool MeetsRange(uint32_t lo, uint32_t hi) {
  return std::ranges::any_of(CODE_RANGES, [=](const battle_step::CodeRange& range) {
    return lo < range.address + range.length && hi > range.address;
  }) || (lo < CALL_SITE + CALL_BYTES.size() && hi > CALL_SITE);
}
static_assert(std::ranges::none_of(SITES, [](const Site& site) {
  return MeetsRange(site.address - SITE_MARGIN, site.address + site.length + SITE_MARGIN);
}) && std::ranges::none_of(SQRT_CALLS, [](uint32_t address) { return MeetsRange(address, address + 5); })
              && std::ranges::none_of(SQRT_TAIL_JUMPS, [](uint32_t address) { return MeetsRange(address, address + 5); })
              && std::ranges::none_of(FOREIGN, [](const Foreign& entry) {
                   return MeetsRange(entry.address, entry.address + std::max<uint32_t>(entry.length, 1));
                 }),
              "no site of ours and no foreign range lies in the pose multiply's code");

inline constexpr size_t MATRIX_FLOATS = 12;
// The two objects the game passes, as far as its function reads and writes them.
struct Pose {
  uint8_t unread = 0;
  uint8_t multiplied = 0;  // set by the function; set already: nothing to do
  uint32_t count = 0;
  float* matrices = nullptr;
};
struct BindPose {
  std::array<uint8_t, 0x10> unread = {};
  uint32_t count = 0;
  const float* matrices = nullptr;
};
static_assert(offsetof(Pose, multiplied) == 0x1 && offsetof(Pose, count) == 0x4 && offsetof(Pose, matrices) == 0x8
              && offsetof(BindPose, count) == 0x10 && offsetof(BindPose, matrices) == 0x18);
using MultiplyFn = void(ATTILA64_GAME_CALL*)(Pose* pose, const BindPose* bind) noexcept;

[[gnu::target("avx2")]] static ATTILA64_GAME_CALL void Multiply(Pose* pose, const BindPose* bind) noexcept {
  const auto game_multiply = reinterpret_cast<MultiplyFn>(uintptr_t{FUNCTION});
  if ((_mm_getcsr() & _MM_MASK_MASK) != _MM_MASK_MASK) {
    game_multiply(pose, bind);
    return;
  }
  if (pose->multiplied != 0) return;
  float* matrix = pose->matrices;
  const float* bind_matrix = bind->matrices;
  for (uint32_t left = std::min(pose->count, bind->count); left != 0; --left) {
    const __m256 bind0 = _mm256_broadcast_ps(reinterpret_cast<const __m128*>(bind_matrix));
    const __m256 bind1 = _mm256_broadcast_ps(reinterpret_cast<const __m128*>(bind_matrix + 4));
    const __m256 bind2 = _mm256_broadcast_ps(reinterpret_cast<const __m128*>(bind_matrix + 8));
    // Rows 0 and 1 of the pose's matrix, then row 2.
    const __m256 rows01 = _mm256_loadu_ps(matrix);
    const __m128 row2 = _mm_loadu_ps(matrix + 8);
    const __m256 sum01 = _mm256_add_ps(
        _mm256_add_ps(_mm256_mul_ps(_mm256_permute_ps(rows01, _MM_SHUFFLE(0, 0, 0, 0)), bind0),
                      _mm256_mul_ps(_mm256_permute_ps(rows01, _MM_SHUFFLE(1, 1, 1, 1)), bind1)),
        _mm256_mul_ps(_mm256_permute_ps(rows01, _MM_SHUFFLE(2, 2, 2, 2)), bind2));
    const __m128 sum2 = _mm_add_ps(
        _mm_add_ps(_mm_mul_ps(_mm_permute_ps(row2, _MM_SHUFFLE(0, 0, 0, 0)), _mm256_castps256_ps128(bind0)),
                   _mm_mul_ps(_mm_permute_ps(row2, _MM_SHUFFLE(1, 1, 1, 1)), _mm256_castps256_ps128(bind1))),
        _mm_mul_ps(_mm_permute_ps(row2, _MM_SHUFFLE(2, 2, 2, 2)), _mm256_castps256_ps128(bind2)));
    const __m256 result01 = _mm256_blend_ps(sum01, _mm256_add_ps(sum01, rows01), 0x88);
    const __m128 result2 = _mm_blend_ps(sum2, _mm_add_ps(sum2, row2), 0x8);
    // Unordered: a NaN on either side, so in any of the three rows (the upper half compares row 1 with zeros).
    const __m256 nan_lanes = _mm256_cmp_ps(result01, _mm256_zextps128_ps256(result2), _CMP_UNORD_Q);
    if (_mm256_movemask_ps(nan_lanes) == 0) [[likely]] {
      _mm256_storeu_ps(matrix, result01);
      _mm_storeu_ps(matrix + 8, result2);
    } else {
      Pose one_matrix = {.count = 1, .matrices = matrix};
      const BindPose one_bind = {.count = 1, .matrices = bind_matrix};
      game_multiply(&one_matrix, &one_bind);
    }
    matrix += MATRIX_FLOATS;
    bind_matrix += MATRIX_FLOATS;
  }
  pose->multiplied = 1;
}

// The jump near the game: jmp qword ptr [rip + 2]; int3; int3; the address, 8-aligned so that it changes in one store.
inline constexpr size_t JUMP_BYTES = 16;
inline constexpr size_t JUMP_ADDRESS_OFFSET = 8;

// What Install placed: the jump near the game and the call's bytes as written.
struct Placement {
  uint8_t* jump = nullptr;
  std::array<uint8_t, CALL_BYTES.size()> written = {};
  bool in = false;
};

[[nodiscard]] inline bool CallHolds(std::span<const uint8_t, CALL_BYTES.size()> bytes) {
  return std::memcmp(reinterpret_cast<const void*>(uintptr_t{CALL_SITE}), bytes.data(), bytes.size()) == 0;
}

// Every stand-down with the jump made ends here: whoever still comes to it then gets the game's function.
inline bool LeadJumpToGame(uint8_t* jump) {
  const uintptr_t target = FUNCTION;
  DWORD close_error = 0;
  return WriteNearCode(jump + JUMP_ADDRESS_OFFSET, {reinterpret_cast<const uint8_t*>(&target), sizeof(target)},
                       &close_error);
}

// The step, for a CPU and Windows with AVX2 (the caller asks cpu_isa.hpp): the code checked, the jump made, a pose of
// this step's own multiplied through it and by the game's function (this CPU, the jump and the way to the game's
// function; that the two agree for every input is the tests' proof), then the call's bytes through the loader. One
// line whatever happens; the bytes in the game decide what was written, not the loader's answer.
inline void Install(const LoaderApi& api, Placement* placement) {
  if (!CallHolds(CALL_BYTES)) {
    api.log("renodx_attila64: pose multiply: the call %#x is not the game's, left out", CALL_SITE);
    return;
  }
  if (!battle_step::CheckCodeRanges(CODE_RANGES, {}, CODE_LINE, api)) return;
  const auto memory = reinterpret_cast<uintptr_t>(api.code_near_game((JUMP_BYTES - 1) + JUMP_BYTES));
  const uintptr_t jump = (memory + (JUMP_BYTES - 1)) & ~(JUMP_BYTES - 1);
  const auto displacement = static_cast<int64_t>(jump) - static_cast<int64_t>(CALL_SITE + CALL_BYTES.size());
  std::array<uint8_t, JUMP_BYTES> jump_code = {0xff, 0x25, 0x02, 0x00, 0x00, 0x00, 0xcc, 0xcc};
  const auto target = reinterpret_cast<uintptr_t>(&Multiply);
  std::memcpy(jump_code.data() + JUMP_ADDRESS_OFFSET, &target, sizeof(target));
  DWORD close_error = 0;
  if (memory == 0 || !std::in_range<int32_t>(displacement)
      || !WriteNearCode(reinterpret_cast<uint8_t*>(jump), jump_code, &close_error)) {
    api.log("renodx_attila64: pose multiply: no code near the game for its jump, left out");
    return;
  }
  FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<const void*>(jump), JUMP_BYTES);

  // Four bones: ordinary numbers, a -0 result, an infinity, and two NaNs that meet.
  std::array<float, 4 * MATRIX_FLOATS> bind_matrices = {};
  std::array<float, 4 * MATRIX_FLOATS> game_matrices = {};
  // Thirds and sevenths as constants: no arithmetic on this thread before its exceptions are masked below.
  constexpr std::array<float, 7> BIND_NUMBERS = {1.F / 3.F,  2.F / 7.F, -1.F / 7.F, 5.F / 3.F,
                                                 -4.F / 7.F, 1.F / 9.F, -2.F / 3.F};
  constexpr std::array<float, 5> POSE_NUMBERS = {-3.F / 7.F, -1.F / 9.F, 1.F / 7.F, 4.F / 9.F, 2.F / 3.F};
  for (size_t index = 0; index < game_matrices.size(); ++index) {
    bind_matrices[index] = BIND_NUMBERS[index % BIND_NUMBERS.size()];
    game_matrices[index] = POSE_NUMBERS[index % POSE_NUMBERS.size()];
  }
  std::fill_n(game_matrices.begin() + MATRIX_FLOATS, MATRIX_FLOATS, -0.0F);
  std::fill_n(bind_matrices.begin() + MATRIX_FLOATS, MATRIX_FLOATS, 1.0F);
  game_matrices[2 * MATRIX_FLOATS] = std::numeric_limits<float>::infinity();
  game_matrices[3 * MATRIX_FLOATS] = std::bit_cast<float>(0x7fc12345u);
  bind_matrices[3 * MATRIX_FLOATS] = std::bit_cast<float>(0xffc54321u);
  std::array<float, 4 * MATRIX_FLOATS> our_matrices = game_matrices;
  const BindPose bind = {.count = 4, .matrices = bind_matrices.data()};
  Pose game_pose = {.count = 4, .matrices = game_matrices.data()};
  Pose our_pose = {.count = 4, .matrices = our_matrices.data()};
  // With every floating-point exception masked for its length (one unmasked on this thread would trap here, and
  // Multiply would compare the game's function with itself); MXCSR is put back as it was.
  const uint32_t mxcsr = _mm_getcsr();
  _mm_setcsr(_MM_MASK_MASK);
  reinterpret_cast<MultiplyFn>(uintptr_t{FUNCTION})(&game_pose, &bind);
  reinterpret_cast<MultiplyFn>(jump)(&our_pose, &bind);
  _mm_setcsr(mxcsr);
  if (std::memcmp(game_matrices.data(), our_matrices.data(), sizeof(game_matrices)) != 0
      || game_pose.multiplied != our_pose.multiplied) {
    LeadJumpToGame(reinterpret_cast<uint8_t*>(jump));
    api.log("renodx_attila64: pose multiply: the check on this CPU failed, left out");
    return;
  }

  std::array<uint8_t, CALL_BYTES.size()> call = {0xe8};
  const auto call_displacement = static_cast<int32_t>(displacement);
  std::memcpy(call.data() + 1, &call_displacement, sizeof(call_displacement));
  api.patch(CALL_SITE, CALL_BYTES.data(), call.data(), call.size());
  if (!CallHolds(call)) {
    LeadJumpToGame(reinterpret_cast<uint8_t*>(jump));
    api.log("renodx_attila64: pose multiply: the call %#x was not written, left out", CALL_SITE);
    return;
  }
  *placement = {.jump = reinterpret_cast<uint8_t*>(jump), .written = call, .in = true};
  // Where our code is, for a profile's samples: the function in the DLL, the jump in no module.
  api.log("renodx_attila64: pose multiply: in (call %#x, jump %#zx, code %p)", CALL_SITE, jump,
          reinterpret_cast<void*>(&Multiply));
}

// The game's start, with the call written: the game's code once more. A range that changed after our write means the
// game's function may no longer compute what ours does, so the jump leads to the game's function (whatever the call
// holds by now: another hook on it may still lead to the jump), and a call that is still ours gets its bytes back. One
// line either way (and CODE_LINE's where a range differs).
inline void RecheckAtGameStart(const LoaderApi& api, Placement* placement) {
  const bool call_ours = CallHolds(placement->written);
  if (battle_step::CheckCodeRanges(CODE_RANGES, {}, CODE_LINE, api)) {
    if (call_ours) {
      api.log("renodx_attila64: pose multiply: in, game code unchanged");
    } else {
      api.log("renodx_attila64: pose multiply: the call %#x changed after we wrote it", CALL_SITE);
    }
    return;
  }
  const bool jump_leads_to_game = LeadJumpToGame(placement->jump);
  const char* outcome = "is no longer ours, left";
  if (call_ours) {
    api.patch(CALL_SITE, placement->written.data(), CALL_BYTES.data(), CALL_BYTES.size());
    outcome = (CallHolds(CALL_BYTES) ? "put back" : "could not be put back");
  }
  api.log("renodx_attila64: pose multiply: off at game start, the call %#x %s, its jump %s", CALL_SITE, outcome,
          jump_leads_to_game ? "now leads to the game's function" : "NOT TURNED, ERROR: OURS MAY RUN ON CHANGED GAME CODE");
  placement->in = false;
}

}  // namespace twattila::attila64_plugin::pose_multiply
