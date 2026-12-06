// Deliberately wrong copies of camera_cut::Test (CUT-T1, d7_camera_cut_reset.md section 4): each mutant changes one
// thing and must fail at least one case; NONE is the unchanged copy, the control, which must pass every case and equal
// camera_cut::Test bit for bit (if the header changes, the control fails and this copy is redone). M6 (a 100 m limit)
// is the runner's move_limit, M9 (the clock stamped on tested frames only) the runner's time base: no copy for them.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "src/games/twattila/camera_cut.hpp"

namespace mutants {

enum class Mutant {
  NONE,              // the control
  GUARD_OFF,         // M1: RATE_RATIO 0
  SPAN_THIS_FRAME,   // M2: span = seconds (no s_last)
  NO_TRANSLATION,    // M3: translation test off
  FORWARD_ONLY,      // M4: forward axis only
  CUT_RATES_LOST,    // M5: a cut frame's rates never stored (the design's first text)
  NOT_NORMALISED,    // M7: axes not normalised
  ONE_RATE,          // M8: one remembered rate instead of two
};

inline twattila::camera_cut::Measure Test(Mutant mutant, const twattila::camera_cut::Pose& previous,
                                          const twattila::camera_cut::Pose& current, float seconds, float move_limit,
                                          twattila::camera_cut::Tracker* tracker) {
  using twattila::camera_cut::RATE_RATIO;
  using twattila::camera_cut::TURN_LIMIT_COSINE;
  const auto dot = [](const std::array<float, 3>& a, const std::array<float, 3>& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
  };
  std::array<float, 3> moved = {};
  for (size_t axis = 0; axis < 3; ++axis) {
    moved[axis] = current.position[axis] - previous.position[axis];
  }
  float least_cosine = 1.f;
  for (size_t axis = (mutant == Mutant::FORWARD_ONLY ? 2 : 0); axis < 3; ++axis) {
    const auto& before = previous.axes[axis];
    const auto& now = current.axes[axis];
    const float cosine = (mutant == Mutant::NOT_NORMALISED
                              ? dot(before, now)
                              : dot(before, now) / std::sqrt(dot(before, before) * dot(now, now)));
    least_cosine = std::min(least_cosine, cosine);
  }
  const float turn_degrees = std::acos(std::clamp(least_cosine, -1.f, 1.f)) * (180.f / std::numbers::pi_v<float>);
  const float move = (mutant == Mutant::NO_TRANSLATION ? 0.f : std::sqrt(dot(moved, moved)));
  const float span = (mutant == Mutant::SPAN_THIS_FRAME ? seconds : std::max(seconds, tracker->seconds));
  const float move_rate = move / span;
  const float turn_rate = turn_degrees / span;
  const float move_recent = (mutant == Mutant::ONE_RATE ? tracker->move_rates[0]
                                                        : std::max(tracker->move_rates[0], tracker->move_rates[1]));
  const float turn_recent = (mutant == Mutant::ONE_RATE ? tracker->turn_rates[0]
                                                        : std::max(tracker->turn_rates[0], tracker->turn_rates[1]));
  const float ratio = (mutant == Mutant::GUARD_OFF ? 0.f : RATE_RATIO);
  const bool cut = (move > move_limit && move_rate > ratio * move_recent)
                   || (least_cosine < TURN_LIMIT_COSINE && turn_rate > ratio * turn_recent);
  if (!(mutant == Mutant::CUT_RATES_LOST && cut)) {
    tracker->move_rates = {move_rate, tracker->move_rates[0]};
    tracker->turn_rates = {turn_rate, tracker->turn_rates[0]};
  }
  tracker->seconds = seconds;
  return {.move = move, .turn_degrees = turn_degrees, .cut = cut};
}

}  // namespace mutants
