// dlaa_bridge.h's PlacesTurn: over frames with and without the Light Bounce, the water's reflections, Softer Water Reflections and
// left-out frames, the texture named as last frame's holds what the helper's copies held before v77 (rt_d3d12.hpp Trace, Paths) and is
// never the one just written. layout.py compiles it (no code) for both builds, then with its planted faults, which must not compile.
#include <array>
#include <cstdint>

#include "dlaa_bridge.h"

using namespace twattila::dlaa_bridge;

namespace {

constexpr uint32_t GROUND = 1;  // what a frame does, one bit each
constexpr uint32_t BOUNCE = 2;
constexpr uint32_t REFLECT = 4;
constexpr uint32_t WATER = 8;   // its reflections start on the water
constexpr uint32_t SOFTER = 16;
constexpr uint32_t LOST = 32;   // the water is written, its request never goes (the helper is still opening)

struct Places {
  uint32_t frame = 0;  // 0: none
  bool water = false;
  bool operator==(const Places&) const = default;
};

struct Counts {
  uint32_t wrong = 0;    // compared with other places than the copies held, with this frame's own, or with some the helper has no eye for
  uint32_t missing = 0;  // nothing to compare with where the copies had it
};

// `frames`: the bits of what each does.
constexpr Counts Run(uint32_t count, const std::array<uint32_t, 6>& frames) {
  PlacesTurn turn;
  std::array<Places, 3> textures = {};
  std::array<bool, 3> sent = {};  // a request came with these places: the helper knows the eye they were seen from
  Places trace_copy;
  Places paths_copy;
  Places water_copy;
  Counts counts;
  const auto compare = [&](uint32_t last, const Places& copy, uint32_t frame) {
    sent[turn.now] = true;
    const Places expected = ((copy.frame + 1 == frame) ? copy : Places{});
    if (last == RT_PLACES_NONE) {
      counts.missing += ((expected.frame != 0) ? 1 : 0);
    } else if (last == turn.now || !sent[last] || textures[last] != expected) {
      ++counts.wrong;
    }
  };
  uint32_t frame = 10;
  for (const uint32_t does : frames) {
    ++frame;
    if ((does & GROUND) == 0) continue;
    textures[turn.TakeGround(count, frame)] = {.frame = frame};
    sent[turn.now] = false;
    compare(turn.trace_last, trace_copy, frame);
    trace_copy = {.frame = frame};
    const Places paths_before = paths_copy;
    if ((does & BOUNCE) != 0) {
      compare(turn.ForPaths(frame), paths_before, frame);
      paths_copy = {.frame = frame};
    }
    if ((does & REFLECT) == 0) continue;
    const bool water = (does & WATER) != 0;
    if (water) {
      textures[turn.TakeWater(count, frame, (does & SOFTER) != 0)] = {.frame = frame, .water = true};
      sent[turn.now] = false;
    }
    if ((does & LOST) != 0) continue;
    if ((does & BOUNCE) == 0) {
      compare(turn.ForPaths(frame), paths_before, frame);
      paths_copy = {.frame = frame, .water = water};
    } else if (water && (does & SOFTER) != 0) {
      compare(turn.ForPaths(frame), ((water_copy.frame + 1 == frame) ? water_copy : paths_before), frame);
      water_copy = {.frame = frame, .water = true};
    } else {
      compare(turn.ForPaths(frame), paths_before, frame);
    }
  }
  return counts;
}

// Every order of three kinds of frame over six frames.
constexpr Counts RunAll(uint32_t count, const std::array<uint32_t, 3>& kinds) {
  Counts counts;
  for (uint32_t order = 0; order < 729; ++order) {
    std::array<uint32_t, 6> frames = {};
    for (uint32_t digits = order; uint32_t& does : frames) {
      does = kinds[digits % 3];
      digits /= 3;
    }
    const Counts run = Run(count, frames);
    counts.wrong += run.wrong;
    counts.missing += run.missing;
  }
  return counts;
}

constexpr Counts DRY = RunAll(2, {0, GROUND | BOUNCE | REFLECT, GROUND | REFLECT});
constexpr Counts BOUNCED = RunAll(2, {GROUND, GROUND | BOUNCE, GROUND | BOUNCE | REFLECT});
constexpr Counts WET = RunAll(3, {0, GROUND | BOUNCE | REFLECT | WATER, GROUND | BOUNCE | REFLECT});
constexpr Counts WET_ALONE = RunAll(3, {GROUND | REFLECT, GROUND | REFLECT | WATER, GROUND | BOUNCE | REFLECT | WATER});
constexpr Counts SOFT = RunAll(3, {GROUND, GROUND | BOUNCE | REFLECT | WATER | SOFTER, GROUND | BOUNCE | REFLECT});
constexpr Counts SOFT_ALONE = RunAll(3, {GROUND | BOUNCE, GROUND | BOUNCE | REFLECT | WATER | SOFTER, GROUND | REFLECT | WATER | SOFTER});
constexpr Counts LOST_SOFT = RunAll(3, {GROUND | BOUNCE | REFLECT | WATER | SOFTER | LOST, GROUND | BOUNCE | REFLECT | WATER | SOFTER, GROUND | BOUNCE | REFLECT});
constexpr Counts LOST_ALONE = RunAll(3, {GROUND | REFLECT | WATER | LOST, GROUND | REFLECT | WATER, GROUND | BOUNCE | REFLECT | WATER | SOFTER});
static_assert(DRY.wrong == 0 && DRY.missing == 0);
static_assert(BOUNCED.wrong == 0 && BOUNCED.missing == 0);
static_assert(WET.wrong == 0 && WET.missing == 0);
static_assert(WET_ALONE.wrong == 0 && WET_ALONE.missing == 0);
static_assert(SOFT.wrong == 0 && SOFT.missing == 0);
static_assert(SOFT_ALONE.wrong == 0 && SOFT_ALONE.missing == 0);
static_assert(LOST_SOFT.wrong == 0 && LOST_SOFT.missing == 0);
static_assert(LOST_ALONE.wrong == 0 && LOST_ALONE.missing == 0);
// Two textures are not enough where the reflections start on the water: last frame's places are gone, or the next frame's light finds
// the water's instead of the ground's. Never made so (no memory for a third: one texture and the helper's copies).
constexpr Counts SHORT = RunAll(2, {GROUND, GROUND | BOUNCE | REFLECT | WATER | SOFTER, GROUND | BOUNCE | REFLECT});
static_assert(SHORT.wrong != 0 && SHORT.missing != 0);

}  // namespace
