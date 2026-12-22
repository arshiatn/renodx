/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <xmmintrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <utility>

#include "battle_step.hpp"
#include "loader_api.h"

// ROW_FORMATION_SORT: which man of a unit takes which place of its formation, the game's sort with the same result for
// every input.
//
// The game's loop takes the candidate with the largest cost, tries to swap its man with every other candidate's in
// order, does the first swap that lowers the two costs' sum and starts again; without one the candidate leaves the
// list and the last one takes its slot. Each try computes both new costs from the start: the place's position, the
// man's offset from it, the squared distance, and with a square root and a division how far the man looks away from it.
//
// - Once per call: nothing the loop or its callees write is read by the positions, so a place's position and a man's
//   offset, position and facing are the same at every try. They come from the game's own functions.
// - A refusal by the distances alone: a cost is the squared distance plus a term that is never below zero, and float
//   addition keeps the order in every rounding mode. So where the two squared distances already add up to the old sum
//   or more, the new sum does too, and the game, which asks for a smaller one, refuses. The other tries get the full
//   cost, in the game's order.
// - Everything unusual is the game's own function, decided before the first write: its light form (one pass, a limit
//   on the cost), a missing man or place, more men than the columns hold, a switch of the game that ties the offset to
//   the place, and any number so large that a cost could overflow, or that is no number.
// The game keeps its candidates in one list for the whole process, without a lock: one thread at a time runs the
// sort, so the columns here are one set too.
namespace twattila::attila64_plugin::formation_sort {

// A pair of the game's list.
struct Pair {
  const uint8_t* man = nullptr;
  const uint8_t* place = nullptr;
  float cost = 0.f;
  uint32_t unused = 0;
};
static_assert(sizeof(Pair) == 24 && offsetof(Pair, cost) == 0x10);

// The costs of a pair without a man and of a pair without a place.
struct EmptyCosts {
  float no_man = 0.f;
  float no_place = FLT_MAX;
};

// The game functions' types, all noexcept like hooks.hpp's. The sort: `passes` 0 = until no candidate is left.
using SortFn = bool(ATTILA64_GAME_CALL*)(const EmptyCosts* empty_costs, Pair* first, Pair* last, void* calculator,
                                         uint32_t passes, float limit) noexcept;
using PlacePositionFn = void(ATTILA64_GAME_CALL*)(float* position, const uint8_t* place) noexcept;
using ManPositionFn = void(ATTILA64_GAME_CALL*)(float* position, const uint8_t* man, const void* place, bool wide,
                                                uint32_t row, bool by_row) noexcept;
using BearingFn = uintptr_t(ATTILA64_GAME_CALL*)(const uint8_t* man) noexcept;  // the low 16 bits

inline constexpr uintptr_t PLACE_POSITION = 0x7f3330;  // three floats: x, height, z
inline constexpr uintptr_t MAN_POSITION = 0x790c40;    // two floats: x and z of a place plus the man's offset
inline constexpr uintptr_t OFFSET_BY_ROW = 0x4c3474a;  // a byte: the offset depends on the place's row
inline constexpr uintptr_t DIRECTIONS = 0x518e320;     // x and z for each of the 65536 bearings
inline constexpr size_t MAN_BEARING_SLOT = 0xb0 / sizeof(void*);
inline constexpr size_t MAN_X = 0x78;
inline constexpr size_t MAN_Z = 0x80;

// A place that adds nothing: x + -0.0 has x's bits (rounding down makes +0 a -0, which no cost sees), so the man's
// position at it is his offset.
struct EmptyPlace {
  std::array<float, 6> position = {-0.f, -0.f, -0.f, 0.f, 0.f, 0.f};
  const void* path_piece = nullptr;
  std::array<uint32_t, 4> rest = {};
};
static_assert(offsetof(EmptyPlace, path_piece) == 0x18);
inline constexpr EmptyPlace EMPTY_PLACE = {};

// The code the reasoning is about, as FNV-1a (64 bits): the sort behind the hook's bytes, its swap step, and what they
// call, without the places the game code row writes: the sort kernels' sites, and the square root's calls with the 16
// bytes on each side that the site generator keeps clear of hashed code.
inline constexpr std::array<battle_step::CodeRange, 13> CODE_RANGES = {{
    {.address = 0x7453c5, .length = 0x115, .hash = 0x9503004bbca4f65f},
    {.address = 0x7454ff, .length = 0x42d, .hash = 0x6afc1a08e72e841f},
    {.address = 0x75a350, .length = 0x16, .hash = 0xa9d35c24e3b6f71a},
    {.address = 0x75a36c, .length = 0x3f, .hash = 0xb5324a1e1d587241},
    {.address = 0x75a3b1, .length = 0x3b, .hash = 0x7cc7866c46dc5b62},
    {.address = 0x75a411, .length = 0x8d, .hash = 0x49c8b05d904920c1},
    {.address = 0x75a4a4, .length = 0x3c, .hash = 0xd6055c924db6d557},
    {.address = 0x75a505, .length = 0x62, .hash = 0x830c8ae7b0c83bfd},
    {.address = 0x790c40, .length = 0x142, .hash = 0x01a3d20bd777ece6},
    {.address = 0x7f3330, .length = 0xb9, .hash = 0x9e079af616749a89},
    {.address = 0x657ce0, .length = 0xa8, .hash = 0xec6daef61b3d464b},
    {.address = 0xd27fc0, .length = 0x17, .hash = 0xcf5af1fe6827d71c},
    {.address = 0x7e4bb0, .length = 0x8, .hash = 0xd1ce33f2d99459ad},
}};
[[nodiscard]] static bool CheckGameCode(const LoaderApi& loader) noexcept {
  return battle_step::CheckCodeRanges(CODE_RANGES, {}, "renodx_attila64: formation sort: game code differs (%#x+%#x)",
                                      loader);
}

inline constexpr size_t LANES = 4;
inline constexpr size_t MAN_LIMIT = 512;
static_assert(MAN_LIMIT % LANES == 0);
// Below this size no sum or product of a cost can overflow, and no number that passes is a NaN.
inline constexpr float VALUE_LIMIT = 0x1p40f;
// The cost of a slot that is no candidate: never the largest, and never enough for a swap.
inline constexpr float NO_CANDIDATE = -FLT_MAX;

// The candidates in the game's order, a column a number: a place and what never leaves it, then its man of the moment.
struct Columns {
  using Column = std::array<float, MAN_LIMIT>;
  alignas(16) Column place_x;
  alignas(16) Column place_z;
  alignas(16) Column cost;
  alignas(16) Column offset_x;
  alignas(16) Column offset_z;
  alignas(16) Column man_x;
  alignas(16) Column man_z;
  alignas(16) Column facing_x;
  alignas(16) Column facing_z;
  std::array<const uint8_t*, MAN_LIMIT> man;
  std::array<Pair*, MAN_LIMIT> pair;
};
static Columns columns;

// The game's full form for [first, last): false = nothing was written, the caller runs the game's function.
[[nodiscard]] static bool Sort(const EmptyCosts& empty_costs, Pair* first, Pair* last, uint32_t passes,
                               float limit) noexcept {
  const auto count = static_cast<size_t>(last - first);
  if (passes != 0 || limit != FLT_MAX || empty_costs.no_man != 0.f || empty_costs.no_place != FLT_MAX || count == 0
      || count > MAN_LIMIT || *reinterpret_cast<const uint8_t*>(OFFSET_BY_ROW) != 0) {
    return false;
  }

  Columns* const c = &columns;
  // The game's cost of a man at a place, its operations one by one.
  const auto cost_of = [c](size_t man, size_t place) {
    const float x = (c->offset_x[man] + c->place_x[place]) - c->man_x[man];
    const float z = (c->offset_z[man] + c->place_z[place]) - c->man_z[man];
    const float squared = (x * x) + (z * z);
    if (!(squared > 0.f)) return squared;
    const float scale = 1.f / _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(squared)));
    const float along = (c->facing_x[man] * (x * scale)) + (c->facing_z[man] * (z * scale));
    return ((along < 1.f) ? (squared + ((1.f - along) * 0.5f)) : squared);
  };

  for (size_t index = 0; index < count; ++index) {
    Pair* const pair = first + index;
    const uint8_t* const man = pair->man;
    if (man == nullptr || pair->place == nullptr) return false;
    std::array<float, 3> place = {};
    reinterpret_cast<PlacePositionFn>(PLACE_POSITION)(place.data(), pair->place);
    std::array<float, 2> offset = {};
    reinterpret_cast<ManPositionFn>(MAN_POSITION)(offset.data(), man, &EMPTY_PLACE, false, 0, false);
    const auto bearing = static_cast<uint16_t>((*reinterpret_cast<const BearingFn* const*>(man))[MAN_BEARING_SLOT](man));
    const float* const facing = reinterpret_cast<const float*>(DIRECTIONS) + (size_t{2} * bearing);
    const std::array<float, 8> values = {place[0],
                                         place[2],
                                         offset[0],
                                         offset[1],
                                         *reinterpret_cast<const float*>(man + MAN_X),
                                         *reinterpret_cast<const float*>(man + MAN_Z),
                                         facing[0],
                                         facing[1]};
    if (!std::ranges::all_of(values, [](float value) { return std::abs(value) < VALUE_LIMIT; })) return false;
    c->place_x[index] = values[0];
    c->place_z[index] = values[1];
    c->offset_x[index] = values[2];
    c->offset_z[index] = values[3];
    c->man_x[index] = values[4];
    c->man_z[index] = values[5];
    c->facing_x[index] = values[6];
    c->facing_z[index] = values[7];
    c->man[index] = man;
    c->pair[index] = pair;
    c->cost[index] = cost_of(index, index);
  }
  std::fill(c->cost.begin() + count, c->cost.begin() + ((count + LANES - 1) & ~(LANES - 1)), NO_CANDIDATE);

  size_t left = count;
  while (left != 0) {
    // The largest cost, the first of equals. No cost is below zero.
    __m128 largest = _mm_setzero_ps();
    for (size_t base = 0; base < left; base += LANES) {
      largest = _mm_max_ps(largest, _mm_load_ps(&c->cost[base]));
    }
    largest = _mm_max_ps(largest, _mm_movehl_ps(largest, largest));
    largest = _mm_max_ps(largest, _mm_shuffle_ps(largest, largest, _MM_SHUFFLE(1, 1, 1, 1)));
    largest = _mm_shuffle_ps(largest, largest, 0);
    size_t worst = 0;
    int equal = 0;
    while ((equal = _mm_movemask_ps(_mm_cmpeq_ps(largest, _mm_load_ps(&c->cost[worst])))) == 0) {
      worst += LANES;
    }
    worst += std::countr_zero(static_cast<uint32_t>(equal));

    const float worst_cost = c->cost[worst];
    c->cost[worst] = NO_CANDIDATE;  // it does not swap with itself
    const __m128 worst_cost_4 = _mm_set1_ps(worst_cost);
    const __m128 worst_place_x = _mm_set1_ps(c->place_x[worst]);
    const __m128 worst_place_z = _mm_set1_ps(c->place_z[worst]);
    const __m128 worst_offset_x = _mm_set1_ps(c->offset_x[worst]);
    const __m128 worst_offset_z = _mm_set1_ps(c->offset_z[worst]);
    const __m128 worst_man_x = _mm_set1_ps(c->man_x[worst]);
    const __m128 worst_man_z = _mm_set1_ps(c->man_z[worst]);
    bool swapped = false;
    for (size_t base = 0; base < left && !swapped; base += LANES) {
      // The other man at the worst one's place, and the worst one's man at the other place.
      const __m128 there_x = _mm_sub_ps(_mm_add_ps(_mm_load_ps(&c->offset_x[base]), worst_place_x),
                                        _mm_load_ps(&c->man_x[base]));
      const __m128 there_z = _mm_sub_ps(_mm_add_ps(_mm_load_ps(&c->offset_z[base]), worst_place_z),
                                        _mm_load_ps(&c->man_z[base]));
      const __m128 here_x = _mm_sub_ps(_mm_add_ps(worst_offset_x, _mm_load_ps(&c->place_x[base])), worst_man_x);
      const __m128 here_z = _mm_sub_ps(_mm_add_ps(worst_offset_z, _mm_load_ps(&c->place_z[base])), worst_man_z);
      const __m128 least = _mm_add_ps(_mm_add_ps(_mm_mul_ps(there_x, there_x), _mm_mul_ps(there_z, there_z)),
                                      _mm_add_ps(_mm_mul_ps(here_x, here_x), _mm_mul_ps(here_z, here_z)));
      const __m128 now = _mm_add_ps(worst_cost_4, _mm_load_ps(&c->cost[base]));
      for (auto open = static_cast<uint32_t>(_mm_movemask_ps(_mm_cmpgt_ps(now, least))); open != 0; open &= open - 1) {
        const size_t other = base + std::countr_zero(open);
        const float new_worst_cost = cost_of(other, worst);
        const float new_other_cost = cost_of(worst, other);
        if (!(worst_cost + c->cost[other] > new_worst_cost + new_other_cost)) continue;
        std::swap(c->offset_x[worst], c->offset_x[other]);
        std::swap(c->offset_z[worst], c->offset_z[other]);
        std::swap(c->man_x[worst], c->man_x[other]);
        std::swap(c->man_z[worst], c->man_z[other]);
        std::swap(c->facing_x[worst], c->facing_x[other]);
        std::swap(c->facing_z[worst], c->facing_z[other]);
        std::swap(c->man[worst], c->man[other]);
        c->cost[worst] = new_worst_cost;
        c->cost[other] = new_other_cost;
        swapped = true;
        break;
      }
    }
    if (swapped) continue;

    // It leaves with the man it has; the last candidate takes its slot.
    c->pair[worst]->man = c->man[worst];
    c->pair[worst]->cost = worst_cost;
    --left;
    c->place_x[worst] = c->place_x[left];
    c->place_z[worst] = c->place_z[left];
    c->cost[worst] = c->cost[left];
    c->offset_x[worst] = c->offset_x[left];
    c->offset_z[worst] = c->offset_z[left];
    c->man_x[worst] = c->man_x[left];
    c->man_z[worst] = c->man_z[left];
    c->facing_x[worst] = c->facing_x[left];
    c->facing_z[worst] = c->facing_z[left];
    c->man[worst] = c->man[left];
    c->pair[worst] = c->pair[left];
    c->cost[left] = NO_CANDIDATE;
  }
  return true;
}

// The check mode (a test key, never a player's): ours on the pairs, then the game's function on a copy made before,
// compared byte for byte. At a difference the game's pairs are taken, one line, and the game's function runs from then on.
// Its lines count the sorts left to the game too: the light form apart, the rest is what ours should have taken.
inline constexpr std::array<uint64_t, 5> CHECK_LINES = {1, 100, 1000, 10000, 100000};
struct State {
  std::atomic<bool> start_pending = false;  // the code check held at init and no game start has taken it yet
  bool on = false;     // from the game's start on, written there on its main thread before any battle
  bool check = false;  // written once at init
  // The sorting thread's.
  uint64_t checked = 0;
  uint64_t checked_men = 0;
  uint64_t light = 0;        // left to the game: its light form
  uint64_t handed_over = 0;  // left to the game: every other
  std::array<Pair, MAN_LIMIT> game_pairs = {};
};
static State state;

// The hook's work: false = the caller runs the game's function.
[[nodiscard]] static bool Run(SortFn original, const EmptyCosts* empty_costs, Pair* first, Pair* last, void* calculator,
                              uint32_t passes, float limit, const LoaderApi& loader) noexcept {
  if (!state.on) return false;
  if (!state.check) return Sort(*empty_costs, first, last, passes, limit);
  const std::span pairs(first, last);
  const bool copied = pairs.size() <= MAN_LIMIT;
  if (copied) {
    std::ranges::copy(pairs, state.game_pairs.begin());
  }
  if (!copied || !Sort(*empty_costs, first, last, passes, limit)) {
    if (passes != 0) {
      ++state.light;
    } else {
      ++state.handed_over;
    }
    return false;
  }
  Pair* const game_pairs = state.game_pairs.data();
  original(empty_costs, game_pairs, game_pairs + pairs.size(), calculator, passes, limit);
  ++state.checked;
  state.checked_men += pairs.size();
  if (std::memcmp(first, game_pairs, pairs.size_bytes()) != 0) {
    std::copy_n(game_pairs, pairs.size(), first);
    state.on = false;
    loader.log("renodx_attila64: formation sort check: DIFFERENT from the game's at sort %llu (%zu men), the game's runs now",
               state.checked, pairs.size());
  } else if (std::ranges::find(CHECK_LINES, state.checked) != CHECK_LINES.end()) {
    loader.log("renodx_attila64: formation sort check: %llu sorts of %llu men equal to the game's, %llu left to the game, "
               "%llu of its light form",
               state.checked, state.checked_men, state.handed_over, state.light);
  }
  return true;
}

}  // namespace twattila::attila64_plugin::formation_sort
