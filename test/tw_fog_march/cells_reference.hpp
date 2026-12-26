/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The light cells' four passes (pick, walk, last frame, neighbours) on the processor, in 64 bits, for bar L9. Written from the design's
// rules in numbers alone, before its writer opened dlaa_helper/rt_fog_cells.hlsl: a difference is a fault of one of the two.
// Changed after the two were laid side by side, each a gap or a slip of the first text:
// - the walk turns away from the lamp's point as the cell's own random point sees it, the one its ray went to (first: as the middle sees it);
// - the far end is the last slice's, near plane + 2000 (first: 2000, 0.3 m short, which cut the end into the slice before);
// - the candidates' way through the list is read from the original: a start and a stride with fractions, both cut only for the number
//   [NV: RTXDI ResamplingFunctions.slangh:2057-2093]; the shader follows it since.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

namespace cells_reference {

using Vector = std::array<double, 3>;
using Row = std::array<double, 4>;
using Cell = std::array<int, 3>;

constexpr uint32_t NONE = ~0u;
constexpr uint32_t CANDIDATES = 32;
constexpr uint32_t NEIGHBOURS = 8;
constexpr double GUARD_BAND = 1.1;
constexpr double REACH = 2000.;
constexpr double FIT_SMOOTH = 0.0131040977;  // torch_falloff.hlsli
constexpr double FIT_LINEAR = 0.0256234743;
constexpr uint32_t KIND_PICK = 54u << 12u;
constexpr uint32_t KIND_REUSE = 55u << 12u;

inline Vector operator+(const Vector& a, const Vector& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
inline Vector operator-(const Vector& a, const Vector& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline Vector operator*(const Vector& a, double b) { return {a[0] * b, a[1] * b, a[2] * b}; }
inline double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
inline double Length(const Vector& a) { return std::sqrt(Dot(a, a)); }
inline Vector Cross(const Vector& a, const Vector& b) {
  return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])};
}

// rt_scene.hlsli Pcg4d and Random, its second lane.
inline std::array<uint32_t, 4> Pcg4d(std::array<uint32_t, 4> v) {
  for (uint32_t& lane : v) lane = (lane * 1664525u) + 1013904223u;
  const auto mix = [&] {
    v[0] += v[1] * v[3];
    v[1] += v[2] * v[0];
    v[2] += v[0] * v[1];
    v[3] += v[1] * v[2];
  };
  mix();
  for (uint32_t& lane : v) lane ^= lane >> 16u;
  mix();
  return v;
}
inline double Random(uint32_t x, uint32_t y, uint32_t frame, uint32_t dimension) {
  return static_cast<double>(Pcg4d({x, y, frame, dimension})[1] >> 8u) / 16777216.;
}

struct Torch {
  Vector place = {};  // from this frame's eye
  double radius = 0.;
  double reach = 0.;
  bool linear = false;
  Vector colour = {};
};

struct Pick {
  uint32_t torch = NONE;
  uint32_t count = 0;
  bool seen = false;
  std::array<double, 2> point = {};  // its two random numbers on the lamp
  double weight = 0.;
  double target = 0.;
  bool doubtful = false;       // a decision on its way lay within the rounding of 32 bits
  bool seen_doubtful = false;  // only whether it is seen did: its torch and its weight are sure
};

// A camera's rows 0, 1 and 3 without the jitter, for places from this frame's eye.
struct Camera {
  Row row_x = {};
  Row row_y = {};
  Row row_w = {};
  double near_plane = 0.;
};

struct Frame {
  Cell size = {};
  uint32_t frame = 0;
  Camera camera;
  Camera last_camera;
  double far_plane = 0.;
  double unit = 1.;         // sun[2].w
  bool history = false;     // false: first frame, new size, reset or camera cut
  bool ends_at_near = true;   // the walk's line also ends at the near plane, as the shader's (the design names the sides and the far plane)
  std::vector<Torch> torches;
  std::vector<uint32_t> last_to_now;  // last frame's number -> this frame's, NONE: gone
  std::array<int, 2> shuffle = {};    // 0 to 3 an axis
  std::function<bool(const Vector& from, const Vector& lamp, bool* close)> blocked;  // `close`: an edge within the rounding of 32 bits
  std::function<double(const Vector& lamp, const Vector& place)> fog_left;
};

class Passes {
 public:
  explicit Passes(const Frame& frame) : in_(frame) {}

  // Last frame's final picks -> this frame's.
  std::vector<Pick> Run(const std::vector<Pick>& last) const {
    std::vector<Pick> picks(Count());
    ForEach([&](const Cell& cell) { picks[Index(cell)] = First(cell); });
    std::vector<Pick> walked = picks;
    ForEach([&](const Cell& cell) { Walk(cell, picks, &walked[Index(cell)]); });
    if (!in_.history) return walked;
    std::vector<Pick> kept = walked;
    ForEach([&](const Cell& cell) { kept[Index(cell)] = Last(cell, walked, last); });
    std::vector<Pick> mixed = kept;
    ForEach([&](const Cell& cell) { mixed[Index(cell)] = Neighbours(cell, kept); });
    return mixed;
  }

  size_t Count() const { return static_cast<size_t>(in_.size[0]) * in_.size[1] * in_.size[2]; }
  size_t Index(const Cell& cell) const {
    return static_cast<size_t>(cell[0]) + (static_cast<size_t>(in_.size[0]) * (cell[1] + (static_cast<size_t>(in_.size[1]) * cell[2])));
  }

 private:
  static constexpr double ROUNDING = 1e-5;       // of a sum
  static constexpr double PLACE_ROUNDING = 1e-4;  // of a cell

  // Several picks into one; the first added goes in first.
  struct Merge {
    Pick kept;
    double sum = 0.;
    uint32_t counts = 0;
    void Add(const Pick& pick, double target, double random) {
      counts = std::min(counts + pick.count, 32767u);
      kept.doubtful = kept.doubtful || pick.doubtful;
      const double weight = (pick.torch == NONE) ? 0. : (target * pick.weight * pick.count);
      if (weight <= 0.) return;
      sum += weight;
      if (std::abs((sum * random) - weight) < ROUNDING * sum) kept.doubtful = true;
      if (sum * random < weight) {
        kept.torch = pick.torch;
        kept.seen = pick.seen;
        kept.point = pick.point;
        kept.target = target;
      }
    }
    Pick Done() {
      kept.count = counts;
      kept.weight = (kept.target > 0. && counts != 0) ? (sum / (kept.target * counts)) : 0.;
      return kept;
    }
  };

  template <class Function>
  void ForEach(const Function& function) const {
    for (int z = 0; z < in_.size[2]; ++z) {
      for (int y = 0; y < in_.size[1]; ++y) {
        for (int x = 0; x < in_.size[0]; ++x) function(Cell{x, y, z});
      }
    }
  }

  double Draw(const Cell& cell, uint32_t dimension) const {
    return Random(static_cast<uint32_t>(cell[0]), static_cast<uint32_t>(cell[1] + (cell[2] * in_.size[1])), in_.frame, dimension);
  }

  // The place at `at` (0 to 1 each way) of the light cells: three planes meet there.
  Vector PlaceAt(const Vector& at) const {
    const Camera& camera = in_.camera;
    const double across = (at[0] * 2.) - 1.;
    const double up = 1. - (at[1] * 2.);
    const double depth = camera.near_plane + (at[2] * at[2] * REACH);
    std::array<Row, 3> planes;
    for (size_t i = 0; i < 4; ++i) {
      planes[0][i] = (camera.row_x[i] / GUARD_BAND) - (across * camera.row_w[i]);
      planes[1][i] = (camera.row_y[i] / GUARD_BAND) - (up * camera.row_w[i]);
      planes[2][i] = camera.row_w[i];
    }
    planes[2][3] -= depth;
    const auto normal = [&](size_t i) { return Vector{planes[i][0], planes[i][1], planes[i][2]}; };
    const Vector bc = Cross(normal(1), normal(2));
    const Vector ca = Cross(normal(2), normal(0));
    const Vector ab = Cross(normal(0), normal(1));
    return ((bc * -planes[0][3]) + (ca * -planes[1][3]) + (ab * -planes[2][3])) * (1. / Dot(normal(0), bc));
  }

  static double Of(const Row& row, const Vector& place, double one) {
    return (row[0] * place[0]) + (row[1] * place[1]) + (row[2] * place[2]) + (row[3] * one);
  }

  static Vector CellsPlace(const Camera& camera, const Vector& place) {
    const double depth = Of(camera.row_w, place, 1.);
    return {(Of(camera.row_x, place, 1.) / GUARD_BAND / depth * 0.5) + 0.5, 0.5 - (Of(camera.row_y, place, 1.) / GUARD_BAND / depth * 0.5),
            std::sqrt(std::max(depth - camera.near_plane, 0.) / REACH)};
  }

  Vector Within(const Cell& cell, const Vector& share) const {
    return PlaceAt({(cell[0] + share[0]) / in_.size[0], (cell[1] + share[1]) / in_.size[1], (cell[2] + share[2]) / in_.size[2]});
  }
  Vector Point(const Cell& cell) const { return Within(cell, {Draw(cell, KIND_PICK), Draw(cell, KIND_PICK + 1u), Draw(cell, KIND_PICK + 2u)}); }

  // rt_light_point.hlsli LightPoint of a real light.
  static Vector Lamp(const Vector& origin, const Torch& torch, const std::array<double, 2>& random) {
    const Vector to_center = torch.place - origin;
    const double squared = Dot(to_center, to_center);
    const double radius_squared = std::min(torch.radius * torch.radius, 0.99 * squared);
    if (!(torch.radius > 0.) || !(squared > radius_squared)) return torch.place;
    const double distance = std::sqrt(squared);
    const Vector axis = to_center * (1. / distance);
    const double share = radius_squared / ((1. + std::sqrt(1. - (radius_squared / squared))) * squared) * (1. - random[1]);
    const double sine_squared = share * (2. - share);
    // Where round the axis the point lies follows rt_scene.hlsli's DiskPoint; the fog's curve over the lamp's way does not feel it.
    const Vector helper = (std::abs(axis[1]) < 0.999) ? Vector{0., 1., 0.} : Vector{1., 0., 0.};
    const Vector tangent = Cross(helper, axis) * (1. / Length(Cross(helper, axis)));
    const Vector other = Cross(axis, tangent);
    const double angle = 6.283185307179586 * random[0];
    const Vector direction = (axis * (1. - share)) + (((tangent * std::cos(angle)) + (other * std::sin(angle))) * std::sqrt(sine_squared));
    return origin + (direction * ((distance * (1. - share)) - std::sqrt(std::max(radius_squared - (squared * sine_squared), 0.))));
  }

  double Target(uint32_t number, const std::array<double, 2>& random, const Vector& place) const {
    const Torch& torch = in_.torches[number];
    if (std::max({torch.colour[0], torch.colour[1], torch.colour[2]}) * in_.unit < 1. / 255.) return 0.;
    const double distance = Length(torch.place - place);
    if (!(distance > 1e-3)) return 0.;
    const double light = Dot(torch.colour, {0.2126, 0.7152, 0.0722}) * (torch.linear ? FIT_LINEAR : FIT_SMOOTH) * torch.reach * torch.reach / (distance * distance);
    return light * in_.fog_left(Lamp(place, torch, random), place);
  }

  Pick First(const Cell& cell) const {
    const auto torches = static_cast<uint32_t>(in_.torches.size());
    Pick pick;
    pick.count = 1;
    if (torches == 0) return pick;
    const Vector place = Point(cell);
    const uint32_t looks = std::min(CANDIDATES, torches);
    const double stride = static_cast<double>(torches) / looks;
    double at = Draw(cell, KIND_PICK + 3u) * torches;
    double sum = 0.;
    for (uint32_t look = 0; look < looks; ++look, at += stride) {
      if (at >= torches) at -= torches;
      if (std::abs(at - std::round(at)) < PLACE_ROUNDING && at != std::round(at)) pick.doubtful = true;
      const uint32_t number = std::min(static_cast<uint32_t>(at), torches - 1u);
      const std::array<double, 2> point = {Draw(cell, KIND_PICK + 4u + (3u * look)), Draw(cell, KIND_PICK + 5u + (3u * look))};
      const double target = Target(number, point, place);
      const double weight = target * torches;
      if (weight <= 0.) continue;
      sum += weight;
      const double taking = sum * Draw(cell, KIND_PICK + 6u + (3u * look));
      if (std::abs(taking - weight) < ROUNDING * sum) pick.doubtful = true;
      if (taking < weight) {
        pick.torch = number;
        pick.point = point;
        pick.target = target;
      }
    }
    if (pick.torch == NONE) return pick;
    pick.weight = sum / (pick.target * looks);
    pick.seen = !in_.blocked(place, Lamp(place, in_.torches[pick.torch], pick.point), &pick.seen_doubtful);
    return pick;
  }

  enum class Answer { NO, DOUBTFUL, YES };

  // One line of cells from `cell` to `end`: whether a cell on it holds the same torch, seen. A doubtful one before a sure one changes nothing.
  Answer SeenAlong(const Cell& cell, const Cell& end, uint32_t torch, const std::vector<Pick>& picks) const {
    Answer answer = Answer::NO;
    if (end == cell) return answer;
    Cell delta = {};
    for (size_t i = 0; i < 3; ++i) delta[i] = std::abs(end[i] - cell[i]);
    const int longest = std::max({delta[0], delta[1], delta[2]});
    Cell error = {longest / 2, longest / 2, longest / 2};
    Cell at = cell;
    for (int look = 0; look <= longest; ++look) {
      for (size_t i = 0; i < 3; ++i) {
        if (at[i] < 0 || at[i] >= in_.size[i]) return answer;
      }
      const Pick& pick = picks[Index(at)];
      if (pick.doubtful || (pick.torch == torch && pick.seen_doubtful)) {
        answer = Answer::DOUBTFUL;
      } else if (pick.torch == torch && pick.seen) {
        return Answer::YES;
      }
      for (size_t i = 0; i < 3; ++i) {
        error[i] -= delta[i];
        if (error[i] < 0) {
          at[i] += (end[i] > cell[i]) ? 1 : -1;
          error[i] += longest;
        }
      }
    }
    return answer;
  }

  void Walk(const Cell& cell, const std::vector<Pick>& picks, Pick* pick) const {
    if (pick->torch == NONE || (pick->seen && !pick->seen_doubtful)) return;
    const Vector center = Within(cell, {0.5, 0.5, 0.5});
    const Vector way = center - Lamp(Point(cell), in_.torches[pick->torch], pick->point);
    // Where the line center + way x t leaves -w <= x <= w, -w <= y <= w, w <= the far end.
    double leaves = 1e30;
    const auto plane = [&](double here, double slope) {  // inside while here + slope x t >= 0
      if (slope < 0.) leaves = std::min(leaves, here / -slope);
    };
    const Camera& camera = in_.camera;
    const double w = Of(camera.row_w, center, 1.);
    const double w_slope = Of(camera.row_w, way, 0.);
    for (const Row* row : {&camera.row_x, &camera.row_y}) {
      const double x = Of(*row, center, 1.) / GUARD_BAND;
      const double slope = Of(*row, way, 0.) / GUARD_BAND;
      plane(w - x, w_slope - slope);
      plane(w + x, w_slope + slope);
    }
    plane(std::min(camera.near_plane + REACH, in_.far_plane) - w, -w_slope);
    if (in_.ends_at_near) plane(w - camera.near_plane, w_slope);
    const Vector end_at = CellsPlace(camera, center + (way * std::max(leaves, 0.)));
    // A side's place is 1 less or more a rounding, and is cut: both cells are right then, and the walk is judged where both agree.
    std::vector<Cell> ends = {Cell{}};
    for (size_t i = 0; i < 3; ++i) {
      const double exact = std::clamp(end_at[i], 0., 1.) * (in_.size[i] - 1);
      const int lower = std::max(static_cast<int>(std::floor(exact - PLACE_ROUNDING)), 0);
      const int upper = std::min(static_cast<int>(std::floor(exact + PLACE_ROUNDING)), in_.size[i] - 1);
      const size_t before = ends.size();
      for (size_t known = 0; known < before; ++known) {
        ends[known][i] = lower;
        if (upper != lower) {
          ends.push_back(ends[known]);
          ends.back()[i] = upper;
        }
      }
    }
    std::array<size_t, 3> answers = {};
    for (const Cell& end : ends) ++answers[static_cast<size_t>(SeenAlong(cell, end, pick->torch, picks))];
    if (answers[static_cast<size_t>(Answer::NO)] == ends.size()) return;  // its own ray's answer stays
    pick->seen = true;
    pick->seen_doubtful = answers[static_cast<size_t>(Answer::YES)] != ends.size();
  }

  Pick Last(const Cell& cell, const std::vector<Pick>& walked, const std::vector<Pick>& last) const {
    Pick own = walked[Index(cell)];
    Walk(cell, walked, &own);
    own.doubtful = own.doubtful || own.seen_doubtful;
    if (!own.seen) own = Pick{.torch = NONE, .count = own.count, .doubtful = own.doubtful};
    Merge merge;
    const Vector place = Point(cell);
    if (own.torch == NONE) {
      merge.Add(own, 0., 0.);
    } else {
      merge.Add(own, Target(own.torch, own.point, place), 0.);
    }
    const Vector was = CellsPlace(in_.last_camera, Within(cell, {0.5, 0.5, 0.5}));
    if (!(was[0] > 0. && was[0] < 1. && was[1] > 0. && was[1] < 1. && was[2] > 0. && was[2] < 1.)) return merge.Done();
    Cell from = {};
    for (size_t i = 0; i < 3; ++i) {
      const double at = was[i] * in_.size[i];
      if (std::abs(at - std::round(at)) < PLACE_ROUNDING) merge.kept.doubtful = true;
      from[i] = static_cast<int>(at);
    }
    for (size_t i = 0; i < 2; ++i) {
      from[i] = ((from[i] + in_.shuffle[i]) ^ 3) - in_.shuffle[i];
      from[i] = std::clamp(from[i], 0, in_.size[i] - 1);
    }
    Pick before = last[Index(from)];
    if (before.doubtful || before.seen_doubtful) merge.kept.doubtful = true;
    if (before.torch == NONE || !before.seen) return merge.Done();
    before.torch = in_.last_to_now[before.torch];
    if (before.torch == NONE) return merge.Done();
    before.count = std::min(before.count, 2u * own.count);
    merge.Add(before, Target(before.torch, before.point, place), Draw(cell, KIND_REUSE));
    return merge.Done();
  }

  Pick Neighbours(const Cell& cell, const std::vector<Pick>& kept) const {
    Merge merge;
    const Vector place = Point(cell);
    const auto add = [&](const Pick& pick, double random) {
      merge.Add(pick, (pick.torch == NONE) ? 0. : Target(pick.torch, pick.point, place), random);
    };
    add(kept[Index(cell)], 0.);
    for (uint32_t draw = 0; draw < NEIGHBOURS; ++draw) {
      Cell other = {};
      for (uint32_t i = 0; i < 3; ++i) {
        const double moved = cell[i] + (((Draw(cell, KIND_REUSE + 1u + (4u * draw) + i) * 2.) - 1.) * 0.8);
        other[i] = std::clamp(static_cast<int>(moved), 0, in_.size[i] - 1);  // cut toward 0
      }
      add(kept[Index(other)], Draw(cell, KIND_REUSE + 4u + (4u * draw)));
    }
    return merge.Done();
  }

  const Frame& in_;
};

}  // namespace cells_reference
