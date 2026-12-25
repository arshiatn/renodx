/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

// Who a draw was in the last frame, for a game whose draws say nothing of it [NV: dxvk-remix a437ee8 rtx_draw_call_tracker.cpp
// :232-360, :366-424 and its repair :651-737], once over all of a frame's draws:
// a. draws equal in everything are one, in both frames (:238-260);
// b. the last frame's equal one: it stands, all bits, no tolerance (rtx_instance_manager.cpp:352-365), its motion the camera's;
// c. of what is left the pairs of one mesh and one material within the reach, the closest first: the same matrix before another
//    one (:283-316), then the distance of the boxes' middles (:318-332), then of the poses (rtx_types.h:125-140), each draw and
//    each past once. With bones the poses' middles must lie within the reach too (:266-272). NVIDIA walks the draws one by one
//    and repairs the pairs after the frame; here all are known, so the repair's order is the only one;
// d. none: new, the camera's motion.
// A program that moves its vertices by the time alone never stands: without another past its own constants are its past, with the
// last frame's time. Copies (instances) have no past to look for: their places are in a buffer.
// b may be answered before, at the draw itself, as NVIDIA's tracker does it (Draw::stands_as): most of a frame stands.
namespace twattila::draw_match {

using Vector = std::array<double, 3>;
constexpr size_t NOT_KNOWN = std::numeric_limits<size_t>::max();

// Where a box and its axes are: the mesh's box moved by the draw's matrix x the mean of the bones it uses [NV:
// rtx_draw_call_tracker.cpp:366-394].
struct Pose {
  Vector middle = {};
  std::array<Vector, 3> axes = {};
};

struct Draw {
  uint64_t mesh = 0;      // program, layout, topology, buffers and ranges
  uint64_t material = 0;  // pixel shader and textures
  uint64_t identity = 0;  // both, and every constant the program reads but the view and the time (Mix)
  bool clock = false;     // moves by the time
  bool copies = false;    // instanced
  bool boxed = false;     // the mesh's box is known: `middle` and `pose` hold
  bool skinned = false;
  std::array<float, 12> matrix = {};  // three rows
  Vector middle = {};                 // the box's, moved by the matrix [NV: :414-415]
  Pose pose;                          // skinned
  size_t stands_as = NOT_KNOWN;       // the past of this identity, where the caller has found it already (the first of its twins)
};

enum class Motion : uint8_t {
  TWIN,    // drawn already this frame
  STANDS,  // the camera's
  NONE,    // the camera's: new
  PAST,    // its own, from `past`
  OWN,     // its own: the time alone moved it
};

struct Match {
  Motion motion = Motion::NONE;
  size_t past = 0;        // PAST: the last frame's draw
  double distance = 0.0;  // PAST: how far the box's middle came
};

// The match's numbers for a trace line.
struct Report {
  uint32_t doubtful = 0;             // matched by place, another free past within twice the distance
  size_t largest_group = 0;          // the most pasts one draw had to choose from
  std::vector<double> beyond_reach;  // the nearest past of each draw that has none within the reach
};

// An identity's next part.
inline void Mix(uint64_t* identity, uint64_t value) {
  *identity = (std::rotl(*identity, 27) ^ value) * 0x9E3779B97F4A7C15ull;
  *identity ^= *identity >> 32;
}

inline void Mix(uint64_t* identity, std::span<const std::byte> bytes) {
  Mix(identity, bytes.size());
  size_t at = 0;
  // Four sums side by side: a character's bones are kilobytes.
  if (std::array<uint64_t, 4> values = {}; bytes.size() >= sizeof(values)) {
    std::array<uint64_t, 4> sums = {};
    sums.fill(*identity);
    for (; at + sizeof(values) <= bytes.size(); at += sizeof(values)) {
      std::memcpy(values.data(), bytes.data() + at, sizeof(values));
      for (size_t part = 0; part < sums.size(); ++part) sums[part] = (std::rotl(sums[part], 27) ^ values[part]) * 0x9E3779B97F4A7C15ull;
    }
    for (const uint64_t sum : sums) Mix(identity, sum);
  }
  for (; at < bytes.size(); at += sizeof(uint64_t)) {
    uint64_t value = 0;
    std::memcpy(&value, bytes.data() + at, std::min(sizeof(value), bytes.size() - at));
    Mix(identity, value);
  }
}

// `point` through a matrix' three rows.
inline Vector Moved(std::span<const double, 12> rows, const Vector& point) {
  Vector moved = {};
  for (size_t row = 0; row < 3; ++row) {
    const auto values = rows.subspan(row * 4, 4);
    moved[row] = (values[0] * point[0]) + (values[1] * point[1]) + (values[2] * point[2]) + values[3];
  }
  return moved;
}

// The match of `draws`, one entry each, against the last frame's (`pasts`; empty: not known). `reach` in the game's units.
inline std::vector<Match> Find(std::span<const Draw> draws, std::span<const Draw> pasts, double reach, Report* report = nullptr) {
  const auto distance_of = [](const Vector& a, const Vector& b) {
    const Vector way = {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
    return std::sqrt((way[0] * way[0]) + (way[1] * way[1]) + (way[2] * way[2]));
  };
  const auto group_of = [](const Draw& draw) {
    uint64_t group = draw.mesh;
    Mix(&group, draw.material);
    return group;
  };
  std::vector<Match> matches(draws.size());
  std::vector<bool> taken(pasts.size(), false);
  std::unordered_map<uint64_t, std::vector<size_t>> groups;  // the pasts of a mesh and a material that a draw below asks for
  for (size_t index = 0; index < draws.size(); ++index) {
    if (draws[index].stands_as == NOT_KNOWN) {
      groups.try_emplace(group_of(draws[index]));
    } else {
      matches[index].motion = Motion::STANDS;
      taken[draws[index].stands_as] = true;
    }
  }
  std::unordered_map<uint64_t, size_t> past_of_identity;
  for (size_t past = 0; past < pasts.size(); ++past) {
    const auto group = groups.find(group_of(pasts[past]));
    if (group == groups.end()) continue;
    // A twin of the last frame is no past of its own.
    if (!past_of_identity.try_emplace(pasts[past].identity, past).second) {
      taken[past] = true;
    } else if (!pasts[past].copies) {
      group->second.push_back(past);
    }
  }
  std::unordered_set<uint64_t> drawn;
  for (size_t index = 0; index < draws.size(); ++index) {
    const Draw& draw = draws[index];
    if (draw.stands_as != NOT_KNOWN) continue;
    if (!drawn.insert(draw.identity).second) {
      matches[index].motion = Motion::TWIN;
      continue;
    }
    if (const auto same = past_of_identity.find(draw.identity); same != past_of_identity.end()) {
      taken[same->second] = true;
      matches[index].motion = Motion::STANDS;
    }
    if (draw.clock) {
      matches[index].motion = Motion::OWN;
    }
  }

  struct Pair {
    bool matrix_differs = false;
    double middles = 0.0;
    double pose_middles = 0.0;
    double pose_axes = 0.0;
    size_t draw = 0;
    size_t past = 0;
  };
  for (auto& [key, group] : groups) std::erase_if(group, [&](size_t past) { return taken[past]; });
  std::vector<Pair> pairs;
  for (size_t index = 0; index < draws.size(); ++index) {
    const Draw& draw = draws[index];
    const Motion motion = matches[index].motion;
    if (draw.copies || motion == Motion::TWIN || motion == Motion::STANDS || (draw.clock && past_of_identity.contains(draw.identity))) continue;
    const std::vector<size_t>& group = groups.at(group_of(draw));
    double nearest = 1e30;
    for (const size_t past : group) {
      const Draw& before = pasts[past];
      Pair pair = {.matrix_differs = std::memcmp(draw.matrix.data(), before.matrix.data(), sizeof(draw.matrix)) != 0, .draw = index, .past = past};
      // Without its box a thing is found at its own matrix alone, a skinned one not at all.
      if (!draw.boxed || !before.boxed) {
        if (pair.matrix_differs || draw.skinned) continue;
      } else {
        pair.middles = distance_of(draw.middle, before.middle);
        if (draw.skinned) {
          pair.pose_middles = distance_of(draw.pose.middle, before.pose.middle);
          for (size_t axis = 0; axis < 3; ++axis) {
            const double turned = distance_of(draw.pose.axes[axis], before.pose.axes[axis]);
            pair.pose_axes += turned * turned;
          }
        }
      }
      const double distance = std::max(pair.middles, pair.pose_middles);
      nearest = std::min(nearest, distance);
      if (distance <= reach) {
        pairs.push_back(pair);
      }
    }
    if (report != nullptr) {
      report->largest_group = std::max(report->largest_group, group.size());
      if (nearest > reach && nearest < 1e30) {
        report->beyond_reach.push_back(nearest);
      }
    }
  }
  std::ranges::sort(pairs, {}, [](const Pair& pair) {
    return std::tie(pair.matrix_differs, pair.middles, pair.pose_middles, pair.pose_axes, pair.draw, pair.past);
  });
  for (const Pair& pair : pairs) {
    Match& match = matches[pair.draw];
    if (match.motion == Motion::PAST || taken[pair.past]) continue;
    taken[pair.past] = true;
    match = {.motion = Motion::PAST, .past = pair.past, .distance = std::max(pair.middles, pair.pose_middles)};
    if (report != nullptr && std::ranges::any_of(pairs, [&](const Pair& other) {
          return other.draw == pair.draw && other.past != pair.past && std::max(other.middles, other.pose_middles) <= match.distance * 2.0;
        })) {
      ++report->doubtful;
    }
  }
  return matches;
}

}  // namespace twattila::draw_match
