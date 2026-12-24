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

#include "effect_calls.hpp"
#include "loader_api.h"
#include "particle_ahead.hpp"
#include "plugin_block.h"
#include "sites.h"

// The test key EffectsTimes (plugin_block.h INI_EFFECTS_TIMES) of the parallel effects row: how many particles the
// effect walks update and how long the walks take on all cores and on one, for the numbers of the Automatic rule
// (hooks.hpp AUTO_ON). At most two log lines per node and LINE_SECONDS, nothing else reads it: the walks' particles and
// times, then what stood in them (the effect types by size, those updated on all cores, the new particles). Without the
// key the walk hook and the type call's test one byte each and keep their tail calls. With it, a frame of ours stands
// around the game's walk and around each type's update.
// Main only, by the walk hook's own thread check (hooks.hpp EffectWalk), so plain values.
namespace twattila::attila64_plugin::effect_times {

inline constexpr int64_t LINE_SECONDS = 5;
// Walks of one line; the rest of a line's span is counted, not sampled (over 800 walks a second).
inline constexpr size_t SAMPLE_LIMIT = 4096;

struct NodeTimes {
  const uint8_t* node = nullptr;  // null: free. Only compared, never read (a node dies with its battle)
  int64_t last_walk = 0;          // the clock at the end of its last walk
  int64_t line_start = 0;         // the clock at the first walk of the line's span; 0: none yet
  uint32_t walks = 0;
  size_t counted = 0;
  std::array<size_t, 2> timed = {};  // per side: 0 one thread, 1 all cores (a type's update of the walk ran on all cores)
  // Sums over the span's walks, for averages. Most of an alone type's effects update one at a time
  // (effect_calls.hpp RunsAlone).
  struct {
    uint64_t of_two = 0;   // types with 2 or more effects
    uint64_t of_many = 0;  // types with EFFECT_TYPE_LIMIT_DEFAULT or more
    uint64_t alone_effects = 0;
    uint64_t on_all_cores = 0;  // types updated on all cores, and their effects
    uint64_t on_all_cores_effects = 0;
    uint64_t new_particles = 0;
    uint32_t new_particles_highest = 0;
    uint32_t room = 0;  // for new particles, the last walk's; 0 also when that walk had no type
  } types;
  std::array<uint32_t, SAMPLE_LIMIT> particles = {};
  std::array<std::array<int64_t, SAMPLE_LIMIT>, 2> ticks = {};
};
// The walk that runs now, for the type call's hook (hooks.hpp EffectTypeEntry).
struct Walk {
  uint8_t* node = nullptr;
  uint32_t types_on_all_cores = 0;
  uint32_t effects_on_all_cores = 0;
  uint32_t new_particles = 0;  // in the node's buffer after the last type; the walk's own end sets it back to 0
  uint32_t room = 0;           // 0: no type of the walk came through our call, or another pipeline
};
struct State {
  bool on = false;
  bool node_limit_logged = false;
  std::array<NodeTimes, particle_ahead::NODE_LIMIT> nodes = {};  // a line of its own each, as the Automatic rule decides
};
static State state;
static Walk current;

// The game's update of one type with `effects` effects has returned (hooks.hpp EffectTypeEntry).
static void CountType(uint32_t effects) noexcept {
  if (effects != 0 && *reinterpret_cast<const uint8_t*>(EFFECT_FLAG) != 0) {
    ++current.types_on_all_cores;
    current.effects_on_all_cores += effects;
  }
  if (auto* pipeline = battle_step::At<uint8_t*>(current.node, effect_calls::NODE_PIPELINE);
      battle_step::At<uintptr_t>(pipeline, 0) == effect_calls::PIPELINE_TABLE) {
    auto* buffer = battle_step::At<uint8_t*>(pipeline, effect_calls::PIPELINE_BUFFER);
    current.new_particles = battle_step::At<uint32_t>(buffer, effect_calls::BUFFER_COUNT);
    current.room = battle_step::At<uint32_t>(buffer, effect_calls::BUFFER_SIZE);
  }
}

// The game's walk (`walk`), timed, with the particles its table held before it. `by_type`: the walk's types decide where
// they run (hooks.hpp EffectWalk::by_type), else the game's flag does before the walk.
static void TimeWalk(uint8_t* node, const char* mode, bool by_type, const LoaderApi& loader, const auto& walk) noexcept {
  LARGE_INTEGER frequency = {};
  LARGE_INTEGER start = {};
  LARGE_INTEGER end = {};
  QueryPerformanceFrequency(&frequency);
  QueryPerformanceCounter(&start);
  auto times = std::ranges::find(state.nodes, node, &NodeTimes::node);
  if (times == state.nodes.end()) {
    // A free entry, or that of the node whose last walk is the oldest.
    times = std::ranges::min_element(state.nodes, {}, &NodeTimes::last_walk);
  }
  const auto start_empty = [&times] {
    times->line_start = 0;
    times->walks = 0;
    times->counted = 0;
    times->timed = {};
    times->types = {};
  };
  current = {.node = node};
  // An entry without a walk for a line's span starts empty, for its own node too: a pause or a loading screen lies
  // between, and the node may be the next battle's at the same address.
  if (times->node == nullptr || start.QuadPart - times->last_walk >= LINE_SECONDS * frequency.QuadPart) {
    times->node = node;
    start_empty();
  } else if (times->node != node) {
    if (!state.node_limit_logged) {
      state.node_limit_logged = true;
      loader.log("renodx_attila64: effects times: more than %zu nodes, the others are not counted", state.nodes.size());
    }
    walk();
    return;
  }
  const uint32_t capacity = *reinterpret_cast<const uint32_t*>(node + EFFECT_TABLE_CAPACITY);
  if (capacity <= particle_ahead::TABLE_SLOT_LIMIT && times->counted < SAMPLE_LIMIT) {
    // The Automatic rule's own sum.
    uint32_t particles = 0;
    particle_ahead::ForEachEffectType(node, [&](uint8_t* type) {
      const uint32_t effects = *reinterpret_cast<const uint32_t*>(type + EFFECT_TYPE_COUNT);
      particles += effects;
      times->types.of_two += ((effects >= 2) ? 1 : 0);
      times->types.of_many += ((effects >= uint32_t{EFFECT_TYPE_LIMIT_DEFAULT}) ? 1 : 0);
      if (effect_calls::RunsAlone(type, effects)) {
        times->types.alone_effects += effects;
      }
      return true;
    });
    times->particles[times->counted++] = particles;
  }
  const bool flag_set = *reinterpret_cast<const uint8_t*>(EFFECT_FLAG) != 0;
  QueryPerformanceCounter(&start);
  walk();
  QueryPerformanceCounter(&end);
  const size_t side = ((by_type ? (current.types_on_all_cores != 0) : flag_set) ? 1 : 0);
  times->types.on_all_cores += current.types_on_all_cores;
  times->types.on_all_cores_effects += current.effects_on_all_cores;
  times->types.new_particles += current.new_particles;
  times->types.new_particles_highest = std::max(times->types.new_particles_highest, current.new_particles);
  times->types.room = current.room;
  times->last_walk = end.QuadPart;
  if (times->line_start == 0) {
    times->line_start = start.QuadPart;
  }
  ++times->walks;
  if (size_t* timed = &times->timed[side]; *timed < SAMPLE_LIMIT) {
    times->ticks[side][(*timed)++] = end.QuadPart - start.QuadPart;
  }
  if (end.QuadPart - times->line_start < LINE_SECONDS * frequency.QuadPart) return;

  // Lowest, median (the upper one of an even count) and highest; 0 of none.
  const auto median = [](auto values) {
    if (values.empty()) return decltype(values[0] + 0){0};
    std::ranges::nth_element(values, values.begin() + (values.size() / 2));
    return values[values.size() / 2] + 0;
  };
  const auto lowest = [](auto values) {
    return (values.empty() ? decltype(values[0] + 0){0} : *std::ranges::min_element(values));
  };
  const auto highest = [](auto values) {
    return (values.empty() ? decltype(values[0] + 0){0} : *std::ranges::max_element(values));
  };
  const auto milliseconds = [&frequency](int64_t ticks) {
    return static_cast<double>(ticks) * 1000.0 / static_cast<double>(frequency.QuadPart);
  };
  const auto particles = std::span(times->particles).first(times->counted);
  const auto one_thread = std::span(times->ticks[0]).first(times->timed[0]);
  const auto all_cores = std::span(times->ticks[1]).first(times->timed[1]);
  loader.log("renodx_attila64: effects times: %s, node %td, %.1f s, %u walks, table of %u slots, particles a walk lowest %u, "
             "median %u, highest %u; all cores %zu walks, median %.3f ms, highest %.3f ms; "
             "one thread %zu walks, median %.3f ms, highest %.3f ms",
             mode, times - state.nodes.begin(), milliseconds(end.QuadPart - times->line_start) / 1000.0, times->walks,
             capacity, lowest(particles), median(particles), highest(particles),
             all_cores.size(), milliseconds(median(all_cores)), milliseconds(highest(all_cores)),
             one_thread.size(), milliseconds(median(one_thread)), milliseconds(highest(one_thread)));
  // Averages a walk; the types' from the walks that were counted.
  const auto average = [](uint64_t sum, size_t walks) {
    return ((walks == 0) ? 0.0 : (static_cast<double>(sum) / static_cast<double>(walks)));
  };
  loader.log("renodx_attila64: effects types: %s, node %td, %.1f s, a walk: %.1f types with 2 or more effects, %.1f with %d "
             "or more, %.0f effects in types that update one at a time; %.1f types on all cores with %.0f effects; new "
             "particles %.0f, highest %u, room %u",
             mode, times - state.nodes.begin(), milliseconds(end.QuadPart - times->line_start) / 1000.0,
             average(times->types.of_two, times->counted), average(times->types.of_many, times->counted),
             EFFECT_TYPE_LIMIT_DEFAULT, average(times->types.alone_effects, times->counted),
             average(times->types.on_all_cores, times->walks), average(times->types.on_all_cores_effects, times->walks),
             average(times->types.new_particles, times->walks), times->types.new_particles_highest, times->types.room);
  start_empty();
}

}  // namespace twattila::attila64_plugin::effect_times
