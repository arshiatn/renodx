/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>

#include "battle_step.hpp"
#include "loader_api.h"
#include "sites.h"

// The test key EffectsTimes (plugin_block.h INI_EFFECTS_TIMES) of the parallel effects row: how many particles the
// effect walks update and how long the walks take on all cores and on one, for the numbers of the Automatic rule
// (hooks.hpp AUTO_ON, AUTO_OFF). At most one log line per LINE_SECONDS, nothing else reads it. Without the key the walk
// hook tests one byte and keeps its tail call. With it, a frame of ours stands around the game's walk.
// Main only, by the walk hook's own thread check (hooks.hpp EffectWalk), so plain values.
namespace twattila::attila64_plugin::effect_times {

inline constexpr int64_t LINE_SECONDS = 10;
// Walks of one line; the rest of a line's span is counted, not sampled (over 800 walks a second).
inline constexpr size_t SAMPLE_LIMIT = 8192;
// A table with more slots is not counted, as the Automatic rule leaves it (hooks.hpp TABLE_SLOT_LIMIT).
inline constexpr uint32_t COUNTED_SLOT_LIMIT = 4096;

struct State {
  bool on = false;
  int64_t line_start = 0;  // the clock at the first walk of the line's span; 0: none yet
  uint32_t walks = 0;
  size_t counted = 0;
  std::array<size_t, 2> timed = {};  // per side: 0 one thread, 1 all cores (the game's flag at the walk)
  std::array<uint32_t, SAMPLE_LIMIT> particles = {};
  std::array<std::array<int64_t, SAMPLE_LIMIT>, 2> ticks = {};
};
static State state;

// The game's walk (`walk`), timed, with the particles its table held before it.
static void TimeWalk(const uint8_t* node, const char* mode, const LoaderApi& loader, const auto& walk) noexcept {
  State* times = &state;
  const uint32_t capacity = *reinterpret_cast<const uint32_t*>(node + EFFECT_TABLE_CAPACITY);
  if (capacity <= COUNTED_SLOT_LIMIT && times->counted < SAMPLE_LIMIT) {
    // The Automatic rule's own sum (hooks.hpp EffectWalkEntry says why the two key tests come first).
    const auto key_equal = reinterpret_cast<bool(ATTILA64_GAME_CALL*)(const void*, const void*) noexcept>(EFFECT_KEY_EQUAL);
    const auto* slots = *reinterpret_cast<const uint8_t* const*>(node + EFFECT_TABLE_SLOTS);
    uint32_t particles = 0;
    for (uint32_t index = 0; index < capacity; ++index) {
      const uint8_t* slot = slots + (index * EFFECT_SLOT_BYTES);
      if (key_equal(slot, node + EFFECT_EMPTY_KEY) || key_equal(slot, node + EFFECT_DELETED_KEY)) continue;
      const auto* type = *reinterpret_cast<const uint8_t* const*>(slot + EFFECT_SLOT_VALUE);
      if (type != nullptr) {
        particles += *reinterpret_cast<const uint32_t*>(type + EFFECT_TYPE_COUNT);
      }
    }
    times->particles[times->counted++] = particles;
  }
  const size_t side = ((*reinterpret_cast<const uint8_t*>(EFFECT_FLAG) != 0) ? 1 : 0);
  LARGE_INTEGER start = {};
  LARGE_INTEGER end = {};
  QueryPerformanceCounter(&start);
  walk();
  QueryPerformanceCounter(&end);
  if (times->line_start == 0) {
    times->line_start = start.QuadPart;
  }
  ++times->walks;
  if (size_t* timed = &times->timed[side]; *timed < SAMPLE_LIMIT) {
    times->ticks[side][(*timed)++] = end.QuadPart - start.QuadPart;
  }
  LARGE_INTEGER frequency = {};
  QueryPerformanceFrequency(&frequency);
  if (end.QuadPart - times->line_start < LINE_SECONDS * frequency.QuadPart) return;

  // Median (the upper one of an even count) and highest; 0 of none.
  const auto median = [](auto values) {
    if (values.empty()) return decltype(values[0] + 0){0};
    std::ranges::nth_element(values, values.begin() + (values.size() / 2));
    return values[values.size() / 2] + 0;
  };
  const auto highest = [](auto values) { return (values.empty() ? decltype(values[0] + 0){0} : *std::ranges::max_element(values)); };
  const auto milliseconds = [&frequency](int64_t ticks) {
    return static_cast<double>(ticks) * 1000.0 / static_cast<double>(frequency.QuadPart);
  };
  const auto particles = std::span(times->particles).first(times->counted);
  const auto one_thread = std::span(times->ticks[0]).first(times->timed[0]);
  const auto all_cores = std::span(times->ticks[1]).first(times->timed[1]);
  loader.log("renodx_attila64: effects times: %s, %.1f s, %u walks, particles a walk median %u, highest %u; all cores %zu "
             "walks, median %.3f ms, highest %.3f ms; one thread %zu walks, median %.3f ms, highest %.3f ms",
             mode, milliseconds(end.QuadPart - times->line_start) / 1000.0, times->walks, median(particles),
             highest(particles), all_cores.size(), milliseconds(median(all_cores)), milliseconds(highest(all_cores)),
             one_thread.size(), milliseconds(median(one_thread)), milliseconds(highest(one_thread)));
  times->line_start = 0;
  times->walks = 0;
  times->counted = 0;
  times->timed = {};
}

}  // namespace twattila::attila64_plugin::effect_times
