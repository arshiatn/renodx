/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <intrin.h>
#include <smmintrin.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <limits>
#include <mutex>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <gtl/phmap.hpp>
#include <include/reshade.hpp>

#include "./dxbc.hpp"

// Where a draw's object stands, for the games whose objects have a matrix each (CryEngine, Unreal): what tells two copies of one
// mesh apart in the rays' scene (rt_core.hpp, Host::object_engine). The Total War games' rigid objects need none of it: their
// instances' rows are in the draw's own stream, which places them.
// NVIDIA's form (RTX Remix, dxvk-remix a437ee8, rtx_draw_call_tracker.cpp): an instance is its geometry, material and
// objectToWorld (:84-138); a draw is matched to the instance with the same one (:237-260), else to the nearest of the same geometry
// not drawn yet this frame within uniqueObjectDistance, which moved there (:317-334; rtx_options.h:527, 300 units), else it is new.
// [as published for D3D11 by the Remix fork Murray2k6/rtx-remix-dx11-dx12-vulkan fb64c57262, src/d3d11/d3d11_rtx.cpp: the matrix is
// searched in the shader's constants, the camera taken out] (the tests in test/tw_object_places draw all three ways).
namespace twattila::object_places {

using Microsoft::WRL::ComPtr;

// How an engine's vertex shaders take their object's matrix.
struct Engine {
  // The matrix's name in the shader's definitions: three rows with the place in their w (CryEngine). Null: a constant buffer's rows
  // 0-2 as the axes and 3 as the place, found by their use (Unreal's Primitive).
  const char* matrix = nullptr;
  // A shader that uses this constant has the matrix's place counted from the camera (CryEngine).
  const char* camera_relative = nullptr;
  float metres = 1.f;  // a unit of the matrix
  // The vertex shaders' other constant buffers shape the mesh too (Unreal: a spline's bends, a cluster's first instance): an object
  // is one with their content, too. CryEngine's are rewritten with things that don't.
  bool other_constants = false;
  // An object has another vertex shader while it moves (CryEngine: one that gives its motion, too): no part of its mesh.
  bool moving_shaders = false;
  // Unreal 4.23: the objects' rows in the structured buffer t0, `OBJECT_ROWS` an object, its number in a stream of the draw; the
  // compute shader that writes the changed rows there (t0 the rows, t1 their numbers, b0[1].w their count, u0 that buffer).
  uint32_t scatter_shader = 0;
};
constexpr Engine CRYENGINE = {.matrix = "ObjWorldMatrix", .camera_relative = "g_VS_ViewProjZeroMatr", .moving_shaders = true};
constexpr Engine UNREAL_4_21 = {.metres = 0.01f, .other_constants = true};
constexpr Engine UNREAL_4_23 = {.metres = 0.01f, .other_constants = true, .scatter_shader = 0x0F4690B3u};

struct Place {
  std::array<float, 3> position = {};  // metres
  std::array<float, 9> axes = {};      // the matrix's rows, without the place
  uint64_t shape = 0;                  // Engine::other_constants' content
};

// The same place: within a millimetre and what a float holds that far out, the matrix within a ten-thousandth of its scale (a
// millimetre at ten metres). [OURS OP-335: Remix compares the matrix bit for bit, :237-260; CryEngine's has the camera added and taken out, a
// sum of two.]
constexpr float PLACE_ROOM = 0.001f;
constexpr float AXIS_ROOM = 0.0001f;
inline bool SamePlace(const Place& first, const Place& second) {
  if (first.shape != second.shape) return false;
  for (size_t axis = 0; axis < first.position.size(); ++axis) {
    const float room = PLACE_ROOM + (4.f * std::numeric_limits<float>::epsilon() * std::abs(first.position[axis]));
    if (!(std::abs(first.position[axis] - second.position[axis]) <= room)) return false;
  }
  float longest = 0.f;
  float apart = 0.f;
  for (size_t value = 0; value < first.axes.size(); ++value) {
    longest = std::max(longest, std::abs(first.axes[value]));
    apart = std::max(apart, std::abs(first.axes[value] - second.axes[value]));
  }
  return apart <= AXIS_ROOM * longest;
}

// The very same place alone: an object's draws within a frame.
inline uint64_t PlaceKey(const Place& place) {
  uint64_t key = 14695981039346656037ull;
  const auto mix = [&key](uint64_t value) { key = (key ^ value) * 1099511628211ull; };
  for (const float value : place.position) mix(std::bit_cast<uint32_t>(value));
  for (const float value : place.axes) mix(std::bit_cast<uint32_t>(value));
  mix(place.shape);
  return key;
}

// An object's rows as the helper's rt_place reads them: rows 0-2 in four texels.
constexpr uint32_t ROW_TEXELS = 4;
using Rows = std::array<float, ROW_TEXELS * 4>;
inline Rows PlaceRows(const Place& place) {
  Rows rows = {};
  for (size_t row = 0; row < place.position.size(); ++row) {
    std::copy_n(place.axes.begin() + (row * 3), 3, rows.begin() + (row * 4));
    rows[(row * 4) + 3] = place.position[row];
  }
  return rows;
}

// A mesh's box in its own space, from the graphics card (rt_object_boxes).
struct Box {
  std::array<float, 3> low = {};
  std::array<float, 3> high = {};
  bool any_corner = false;
};

// [NV: dxvk-remix rtx_options.h:527 uniqueObjectDistance: how far a thing goes in a frame at most, a game's own setting: too far, and
// things that stand in a row take each other's places.] [OURS OP-341: the number; here fence pieces stand 2 m apart, stakes closer.]
constexpr float UNIQUE_OBJECT_DISTANCE = 0.5f;  // metres
constexpr size_t OBJECTS_TO_KEEP = 10'000;      // [NV: rtx_options.h:668 numObjectsToKeep: all things, drawn or not]

// One thing: a mesh and where it stands.
struct Instance {
  Place place;               // as it was drawn first where it stands
  uint64_t mesh = 0;         // its mesh's key in the rays' scene (geometry and shape)
  uint64_t first_frame = 0;
  uint64_t last_frame = 0;
  uint64_t moved_frame = 0;  // came to another place last (0: never)
  uint64_t alone_frame = 0;  // captured for that frame alone last
  uint64_t changed_frame = 0;  // came in another shape last
  std::array<float, 3> middle = {};  // its box's in the world, metres; its place while there is no box
  bool boxed = false;
};

// The view as dlaa_helper/rt_kept_view.hlsli has it, the same sums: solved once a trace, then asked for each undrawn thing's box.
class View {
 public:
  using Vector = std::array<float, 3>;

  explicit View(const std::array<float, 16>& view_projection) {
    const auto row = [&](size_t index) { return Vector{view_projection[index * 4], view_projection[(index * 4) + 1], view_projection[(index * 4) + 2]}; };
    const Vector right = row(0);
    const Vector up = row(1);
    const Vector depth = row(3);
    const Vector from_right = Cross(up, depth);
    const Vector from_up = Cross(depth, right);
    const Vector from_depth = Cross(right, up);
    const float determinant = Dot(right, from_right);
    for (size_t axis = 0; axis < camera_.size(); ++axis) {
      camera_[axis] = -((from_right[axis] * view_projection[3]) + (from_up[axis] * view_projection[7]) + (from_depth[axis] * view_projection[15])) / determinant;
      for (size_t edge = 0; edge < edges_.size(); ++edge) {
        const float side = ((edge & 1) != 0 ? from_right[axis] : -from_right[axis]);
        const float height = ((edge & 2) != 0 ? from_up[axis] : -from_up[axis]);
        edges_[edge][axis] = (from_depth[axis] + side + height) / determinant;
      }
    }
    const float slope = Dot(row(2), from_depth) / determinant;
    const float start = Dot(row(2), camera_) + view_projection[11];
    // Unreal's projection has no far plane: 1,000 km stands for it.
    const float at_zero = (std::abs(slope) < 1e-6f ? 1e6f : (-start / slope));
    const float at_one = (std::abs(1.f - slope) < 1e-6f ? 1e6f : (start / (1.f - slope)));
    near_depth_ = std::max(std::min(at_zero, at_one), 0.f);
    far_depth_ = std::max(at_zero, at_one);
    for (size_t axis = 0; axis < depth.size(); ++axis) {
      normals_[0].axis[axis] = depth[axis] + right[axis];
      normals_[1].axis[axis] = depth[axis] - right[axis];
      normals_[2].axis[axis] = depth[axis] + up[axis];
      normals_[3].axis[axis] = depth[axis] - up[axis];
      normals_[4].axis[axis] = depth[axis];
    }
    for (Side& normal : normals_) {
      normal = Reach(normal.axis);
    }
    crossed_ = {Unit(from_right), Unit(from_up), Unit(edges_[0]), Unit(edges_[1]), Unit(edges_[2]), Unit(edges_[3])};
  }

  // Whether `box`, placed by `rows`, reaches into it.
  [[nodiscard]] bool Holds(const Box& box, const Rows& rows) const {
    Vector middle = {};
    Vector own_middle = {};
    std::array<Vector, 3> axes = {};
    Vector extents = {};
    for (size_t axis = 0; axis < middle.size(); ++axis) own_middle[axis] = (box.low[axis] + box.high[axis]) * 0.5f;
    for (size_t axis = 0; axis < middle.size(); ++axis) {
      const size_t row = axis * 4;
      middle[axis] = (rows[row] * own_middle[0]) + (rows[row + 1] * own_middle[1]) + (rows[row + 2] * own_middle[2]) + rows[row + 3] - camera_[axis];
      const Vector along = {rows[axis], rows[axis + 4], rows[axis + 8]};
      const float size = std::sqrt(Dot(along, along));
      axes[axis] = {along[0] / size, along[1] / size, along[2] / size};
      extents[axis] = (box.high[axis] - box.low[axis]) * 0.5f * size;
    }
    const auto separates = [&](const Side& side) {
      const float at = Dot(middle, side.axis);
      const float reach = (extents[0] * std::abs(Dot(axes[0], side.axis))) + (extents[1] * std::abs(Dot(axes[1], side.axis)))
                          + (extents[2] * std::abs(Dot(axes[2], side.axis)));
      return at - reach > side.high || at + reach < side.low;
    };
    // Its four sides, then its depth: most boxes outside it leave here.
    if (std::ranges::any_of(normals_, separates)) return false;
    for (const Vector& axis : axes) {
      if (separates(Reach(axis))) return false;
      for (const Vector& edge : crossed_) {
        // Nearly parallel edges give no axis (Remix's 0.1).
        if (const Vector crossed = Cross(axis, edge); Dot(crossed, crossed) > 0.1f && separates(Reach(crossed))) return false;
      }
    }
    return true;
  }

 private:
  // An axis and how far the view goes along it.
  struct Side {
    Vector axis = {};
    float low = 0.f;
    float high = 0.f;
  };

  static float Dot(const Vector& first, const Vector& second) { return (first[0] * second[0]) + (first[1] * second[1]) + (first[2] * second[2]); }
  static Vector Cross(const Vector& first, const Vector& second) {
    return {(first[1] * second[2]) - (first[2] * second[1]), (first[2] * second[0]) - (first[0] * second[2]), (first[0] * second[1]) - (first[1] * second[0])};
  }
  static Vector Unit(const Vector& along) {
    const float size = std::sqrt(Dot(along, along));
    return {along[0] / size, along[1] / size, along[2] / size};
  }
  [[nodiscard]] Side Reach(const Vector& axis) const {
    const std::array<float, 4> along = {Dot(edges_[0], axis), Dot(edges_[1], axis), Dot(edges_[2], axis), Dot(edges_[3], axis)};
    const auto [low, high] = std::ranges::minmax(along);
    return {.axis = axis, .low = std::min(low * near_depth_, low * far_depth_), .high = std::max(high * near_depth_, high * far_depth_)};
  }

  Vector camera_ = {};
  std::array<Vector, 4> edges_ = {};  // a point t along one is t metres deep
  float near_depth_ = 0.f;
  float far_depth_ = 0.f;
  std::array<Side, 5> normals_ = {};
  std::array<Vector, 6> crossed_ = {};
};

// The one list of things [NV: dxvk-remix rtx_draw_call_tracker.cpp]: each draw finds its own or makes one, and once a trace, after the
// frame's draws, those that the game drew no more go or stay. What it holds is the rays' scene of these meshes, all of it.
class Tracker {
 public:
  enum class Found : uint8_t { SAME, CHANGED, MOVED, NEW };
  struct Drawn {
    Instance* thing = nullptr;  // until the next call
    Found found = Found::SAME;
    bool shape_beside = false;  // a new shape where two or more stand
  };
  // Why undrawn things went.
  struct Gone {
    uint32_t in_view = 0;
    uint32_t once = 0;   // seen in one frame alone
    uint32_t moving = 0;  // as they were seen last
    uint32_t mesh = 0;   // without a mesh, or one without a corner
    uint32_t cut = 0;
    uint32_t most = 0;  // OBJECTS_TO_KEEP
    uint32_t no_box = 0;  // stayed: their boxes aren't back yet
  };

  // The thing a draw of `geometry` at `place` is; `mesh`: its key with the place's shape.
  Drawn Draw(uint64_t geometry, uint64_t mesh, const Place& place, bool other_constants, uint64_t frame) {
    Group& group = groups_[geometry];
    const Middle where = MiddleOf(mesh, place);
    const auto& middle = where.point;
    // 1. The very same [NV: :84-138, :237-260].
    Instance* found = At(&group, mesh, place, where);
    if (found != nullptr) {
      found->last_frame = frame;
      return {.thing = found};
    }
    // 2a. [OURS OP-302: hers finds a new shape by its box alone (:288, :317-334), which comes some frames late here.] The only thing at
    // this pivot keeps its history in another shape. Of several there (a spline's pieces) nothing tells which it was: each its own.
    bool shape_beside = false;
    if (other_constants) {
      uint32_t standing = 0;
      std::array<float, 3> pivot_room = {};
      for (size_t axis = 0; axis < pivot_room.size(); ++axis) {
        pivot_room[axis] = PLACE_ROOM + (5.f * std::numeric_limits<float>::epsilon() * std::abs(place.position[axis]));
      }
      Place stand = place;
      group.by_pivot.Near(group.things, place.position, pivot_room, [&](Instance& thing) {
        stand.shape = thing.place.shape;
        if (&thing == found || !SamePlace(thing.place, stand)) return;
        ++standing;
        found = &thing;
      });
      shape_beside = standing > 1;
      if (standing == 1 && found->last_frame + 1 == frame) {
        if (found->changed_frame + 1 == frame) {
          found->alone_frame = frame;
        }
        found->changed_frame = frame;
        found->last_frame = frame;
        found->mesh = mesh;
        found->place.shape = place.shape;
        Refile(&group, static_cast<uint32_t>(found - group.things.data()), other_constants);
        return {.thing = found, .found = Found::CHANGED};
      }
      found = nullptr;
    }
    // 2b. The nearest one not drawn in this frame moved here [NV: :317-334, :153-178].
    if (where.boxed) {
      float nearest = UNIQUE_OBJECT_DISTANCE * UNIQUE_OBJECT_DISTANCE;
      group.by_middle.Near(group.things, middle, {UNIQUE_OBJECT_DISTANCE, UNIQUE_OBJECT_DISTANCE, UNIQUE_OBJECT_DISTANCE}, [&](Instance& thing) {
        if (thing.last_frame == frame || !thing.boxed) return;
        float squared = 0.f;
        for (size_t axis = 0; axis < middle.size(); ++axis) squared += (thing.middle[axis] - middle[axis]) * (thing.middle[axis] - middle[axis]);
        if (squared > nearest || (found != nullptr && squared == nearest)) return;
        nearest = squared;
        found = &thing;
      });
    }
    if (found != nullptr) {
      found->place = place;
      found->mesh = mesh;
      found->moved_frame = frame;
      found->last_frame = frame;
      Refile(&group, static_cast<uint32_t>(found - group.things.data()), other_constants);
      return {.thing = found, .found = Found::MOVED, .shape_beside = shape_beside};
    }
    // 3. A new one [NV: :337-358].
    group.other_constants = other_constants;
    File(&group, {.place = place, .mesh = mesh, .first_frame = frame, .last_frame = frame, .middle = middle, .boxed = where.boxed});
    return {.thing = &group.things.back(), .found = Found::NEW, .shape_beside = shape_beside};
  }

  // One mesh had two keys, `from` as the shadow maps drew it and `to` as the view does: `from`'s things of this shape are `to`'s from now on,
  // each once. [NV: rtx_draw_call_tracker.cpp:153-178 reassociateMatch: the same thing under a new key, the old one is gone.] [OURS OP-336: all
  // of a mesh at once; the shadow maps' draws aren't in her scene (d3d9_rtx.cpp:522-536). Undrawn under the old key, those out of view would
  // stay beside what is drawn under the new one.]
  void HandOver(uint64_t from, uint64_t to, uint64_t shape, uint64_t mesh) {
    const auto source = groups_.find(from);
    if (source == groups_.end()) return;
    std::vector<Instance> taken;
    Erase(&source->second, [&](const Instance& thing) {
      if (thing.place.shape != shape) return false;
      taken.push_back(thing);
      return true;
    });
    if (taken.empty()) return;
    Group& group = groups_[to];
    for (Instance& thing : taken) {
      const Middle where = MiddleOf(mesh, thing.place);
      if (Instance* const there = At(&group, mesh, thing.place, where); there != nullptr) {
        there->first_frame = std::min(there->first_frame, thing.first_frame);
        there->last_frame = std::max(there->last_frame, thing.last_frame);
        continue;
      }
      thing.mesh = mesh;
      thing.middle = where.point;
      thing.boxed = where.boxed;
      File(&group, thing);
    }
  }

  // `mesh` is captured (again): its box is on its way, told apart from an earlier capture's by what this returns. `over_gone`: over one whose
  // buffers went or were written again, so its undrawn things go with it.
  uint64_t Captured(uint64_t geometry, uint64_t mesh, bool over_gone, uint64_t frame) {
    boxes_[mesh] = {.capture = ++captures_};
    if (const auto group = groups_.find(geometry); group != groups_.end()) {
      if (over_gone) {
        Erase(&group->second, [&](const Instance& thing) { return thing.mesh == mesh && thing.last_frame != frame; });
      }
      RefileMesh(&group->second, mesh);
    }
    return captures_;
  }
  void SetBox(uint64_t geometry, uint64_t mesh, uint64_t capture, const Box& box) {
    const auto found = boxes_.find(mesh);
    if (found == boxes_.end() || found->second.capture != capture) return;
    found->second.box = box;
    found->second.back = true;
    if (const auto group = groups_.find(geometry); group != groups_.end()) {
      RefileMesh(&group->second, mesh);
    }
  }

  // Once a trace, after the frame's draws and before the scene is made of what is left [NV: :541-626]. `known`: whether a mesh is in the
  // rays' scene. What stays has no time limit.
  Gone Keep(uint64_t frame, bool cut, const View& view, const auto& known) {
    Gone gone;
    if (cut || count_ >= OBJECTS_TO_KEEP) {
      const size_t before = count_;
      ForgetUndrawn(frame);
      (cut ? gone.cut : gone.most) = static_cast<uint32_t>(before - count_);
      return gone;
    }
    for (auto& [geometry, group] : groups_) {
      uint64_t mesh = 0;
      bool there = false;
      const BoxState* box = nullptr;
      Erase(&group, [&](const Instance& thing) {
        if (thing.last_frame == frame) return false;
        if (box == nullptr || thing.mesh != mesh) {
          mesh = thing.mesh;
          there = known(mesh);
          const auto found = boxes_.find(mesh);
          box = (found != boxes_.end() ? &found->second : nullptr);
        }
        uint32_t* why = nullptr;
        if (thing.first_frame == thing.last_frame) {
          why = &gone.once;
        } else if (thing.moved_frame == thing.last_frame) {
          why = &gone.moving;
        } else if (!there || box == nullptr || (box->back && !box->box.any_corner)) {
          why = &gone.mesh;
        } else if (!box->back) {
          // [OURS OP-337: hers has a box at the draw and drops what has none; ours is two or three frames behind.]
          ++gone.no_box;
        } else if (view.Holds(box->box, PlaceRows(thing.place))) {
          why = &gone.in_view;
        }
        if (why == nullptr) return false;
        ++*why;
        return true;
      });
    }
    EraseEmpty();
    return gone;
  }

  // Everything not drawn since `frame`.
  void ForgetUndrawn(uint64_t frame) {
    for (auto& [geometry, group] : groups_) {
      Erase(&group, [frame](const Instance& thing) { return thing.last_frame < frame; });
    }
    EraseEmpty();
  }
  // The boxes of meshes that are gone from the rays' scene and that no thing has.
  void ForgetBoxes(const auto& known) {
    gtl::flat_hash_set<uint64_t> held;
    ForEach([&](const Instance& thing) { held.insert(thing.mesh); });
    erase_if(boxes_, [&](const auto& box) { return !held.contains(box.first) && !known(box.first); });
  }
  void Clear() {
    groups_.clear();
    boxes_.clear();
    count_ = 0;
  }

  [[nodiscard]] bool Holds(uint64_t geometry) const {
    const auto group = groups_.find(geometry);
    return group != groups_.end() && !group->second.things.empty();
  }
  [[nodiscard]] size_t Count() const { return count_; }
  // Each thing, those of one mesh after each other.
  void ForEach(const auto& take) {
    for (auto& [geometry, group] : groups_) {
      if (!group.other_constants) {
        for (const Instance& thing : group.things) take(thing);
        continue;
      }
      ordered_.clear();
      for (const Instance& thing : group.things) ordered_.push_back(&thing);
      std::ranges::stable_sort(ordered_, {}, &Instance::mesh);
      for (const Instance* thing : ordered_) take(*thing);
    }
  }

 private:
  static constexpr float CELL = 1.f;  // metres: twice the distance [NV: :264, :342]
  static constexpr size_t WALKED = 8;  // so few are asked one after the other
  static constexpr uint32_t NONE = UINT32_MAX;

  // Things by the cell of a point of theirs: a chain of indices a cell.
  class Grid {
   public:
    void Add(const std::array<float, 3>& point, uint32_t index) {
      if (next_.size() <= index) {
        next_.resize(size_t{index} + 1, NONE);
        cells_.resize(size_t{index} + 1);
      }
      cells_[index] = Cell({Floor(point[0]), Floor(point[1]), Floor(point[2])});
      const auto [head, first] = heads_.try_emplace(cells_[index], index);
      next_[index] = (first ? NONE : std::exchange(head->second, index));
    }
    void Remove(uint32_t index) {
      const auto head = heads_.find(cells_[index]);
      if (head->second != index) {
        uint32_t before = head->second;
        while (next_[before] != index) before = next_[before];
        next_[before] = next_[index];
      } else if (next_[index] != NONE) {
        head->second = next_[index];
      } else {
        heads_.erase(head);
      }
    }
    // Each thing within `room` of `point`, and some farther ones, maybe one of them twice.
    void Near(std::vector<Instance>& things, const std::array<float, 3>& point, const std::array<float, 3>& room, const auto& take) const {
      std::array<int64_t, 3> low = {};
      std::array<int64_t, 3> high = {};
      double cells = 1.0;
      for (size_t axis = 0; axis < point.size(); ++axis) {
        low[axis] = Floor(point[axis] - room[axis]);
        high[axis] = Floor(point[axis] + room[axis]);
        cells *= static_cast<double>(high[axis] - low[axis]) + 1.0;
      }
      if (things.size() <= WALKED || cells > static_cast<double>(things.size())) {
        for (Instance& thing : things) take(thing);
        return;
      }
      for (int64_t x = low[0]; x <= high[0]; ++x) {
        for (int64_t y = low[1]; y <= high[1]; ++y) {
          for (int64_t z = low[2]; z <= high[2]; ++z) {
            const auto head = heads_.find(Cell({x, y, z}));
            for (uint32_t index = (head != heads_.end() ? head->second : NONE); index != NONE; index = next_[index]) take(things[index]);
          }
        }
      }
    }

   private:
    // Within what a double keeps whole: a place from a broken matrix has a cell too.
    static int64_t Floor(float value) { return static_cast<int64_t>(std::floor(std::clamp(static_cast<double>(value) / CELL, -1e15, 1e15))); }
    static uint64_t Cell(const std::array<int64_t, 3>& at) {
      uint64_t cell = 14695981039346656037ull;
      for (const int64_t axis : at) cell = (cell ^ static_cast<uint64_t>(axis)) * 1099511628211ull;
      return cell;
    }

    gtl::flat_hash_map<uint64_t, uint32_t> heads_;
    std::vector<uint32_t> next_;
    std::vector<uint64_t> cells_;
  };

  struct Group {
    std::vector<Instance> things;
    Grid by_middle;
    Grid by_pivot;  // with Engine::other_constants alone
    bool other_constants = false;
  };
  struct BoxState {
    uint64_t capture = 0;
    bool back = false;
    Box box;
  };
  struct Middle {
    std::array<float, 3> point;
    bool boxed;
    float own;  // |x| + |y| + |z| of it in the mesh's own space
  };

  [[nodiscard]] Middle MiddleOf(uint64_t mesh, const Place& place) const {
    const auto found = boxes_.find(mesh);
    if (found == boxes_.end() || !found->second.back || !found->second.box.any_corner) return {.point = place.position, .boxed = false, .own = 0.f};
    const Box& box = found->second.box;
    const std::array<float, 3> own = {(box.low[0] + box.high[0]) * 0.5f, (box.low[1] + box.high[1]) * 0.5f, (box.low[2] + box.high[2]) * 0.5f};
    Middle middle = {.point = place.position, .boxed = true, .own = std::abs(own[0]) + std::abs(own[1]) + std::abs(own[2])};
    for (size_t row = 0; row < own.size(); ++row) {
      for (size_t axis = 0; axis < own.size(); ++axis) middle.point[row] += place.axes[(row * 3) + axis] * own[axis];
    }
    return middle;
  }
  // The thing of `mesh` that stands at `place`; null: none.
  static Instance* At(Group* group, uint64_t mesh, const Place& place, const Middle& middle) {
    float longest = 0.f;
    for (const float axis : place.axes) longest = std::max(longest, std::abs(axis));
    std::array<float, 3> room = {};
    for (size_t axis = 0; axis < room.size(); ++axis) {
      room[axis] = PLACE_ROOM + (5.f * std::numeric_limits<float>::epsilon() * (std::abs(place.position[axis]) + std::abs(middle.point[axis])))
                   + (AXIS_ROOM * longest * middle.own);
    }
    Instance* found = nullptr;
    group->by_middle.Near(group->things, middle.point, room, [&](Instance& thing) {
      if (found == nullptr && thing.mesh == mesh && SamePlace(thing.place, place)) {
        found = &thing;
      }
    });
    return found;
  }
  void File(Group* group, const Instance& thing) {
    const auto index = static_cast<uint32_t>(group->things.size());
    group->things.push_back(thing);
    group->by_middle.Add(thing.middle, index);
    if (group->other_constants) {
      group->by_pivot.Add(thing.place.position, index);
    }
    ++count_;
  }
  void Refile(Group* group, uint32_t index, bool other_constants) {
    Instance& thing = group->things[index];
    const Middle middle = MiddleOf(thing.mesh, thing.place);
    group->by_middle.Remove(index);
    group->by_middle.Add(middle.point, index);
    if (other_constants) {
      group->by_pivot.Remove(index);
      group->by_pivot.Add(thing.place.position, index);
    }
    thing.middle = middle.point;
    thing.boxed = middle.boxed;
  }
  void RefileMesh(Group* group, uint64_t mesh) {
    for (uint32_t index = 0; index < group->things.size(); ++index) {
      if (group->things[index].mesh == mesh) Refile(group, index, group->other_constants);
    }
  }
  // The last one takes a gone one's index.
  void Erase(Group* group, const auto& gone) {
    auto& things = group->things;
    for (uint32_t index = 0; index < things.size();) {
      if (!gone(things[index])) {
        ++index;
        continue;
      }
      const auto last = static_cast<uint32_t>(things.size() - 1);
      group->by_middle.Remove(index);
      if (group->other_constants) {
        group->by_pivot.Remove(index);
      }
      if (index != last) {
        group->by_middle.Remove(last);
        group->by_middle.Add(things[last].middle, index);
        if (group->other_constants) {
          group->by_pivot.Remove(last);
          group->by_pivot.Add(things[last].place.position, index);
        }
        things[index] = things[last];
      }
      things.pop_back();
      --count_;
    }
  }
  void EraseEmpty() {
    erase_if(groups_, [](const auto& group) { return group.second.things.empty(); });
  }

  gtl::flat_hash_map<uint64_t, Group> groups_;  // by geometry
  gtl::flat_hash_map<uint64_t, BoxState> boxes_;  // by mesh
  std::vector<const Instance*> ordered_;
  uint64_t captures_ = 0;
  size_t count_ = 0;
};

// The triangles of new meshes a frame may take: Remix's BLAS build budget (rtx_blas_build_budget.h:51-72: 30 million a second,
// by the frame's time within 1/240 to 1/20 s, four times as many for 30 frames after a cut), so a new scene comes in over a few frames
// and no frame waits for all of it. The mesh that reaches it still goes in, however large.
struct Budget {
  static constexpr double TRIANGLES_A_SECOND = 30.0e6;
  static constexpr double SHORTEST = 1.0 / 240.0;
  static constexpr double LONGEST = 1.0 / 20.0;
  static constexpr uint64_t CUT_FACTOR = 4;
  static constexpr uint64_t CUT_FRAMES = 30;

  void Begin(uint64_t frame, double seconds, bool cut) {
    if (cut) {
      cut_until = frame + CUT_FRAMES;
    }
    const auto share = static_cast<uint64_t>(TRIANGLES_A_SECOND * std::clamp(seconds, SHORTEST, LONGEST));
    room = (frame < cut_until ? share * CUT_FACTOR : share);
    taken = 0;
  }
  [[nodiscard]] bool Full() const { return taken >= room; }

  uint64_t room = 0;
  uint64_t taken = 0;
  uint64_t cut_until = 0;
};

// Where a vertex shader takes its object's matrix from, and what else of its inputs shapes its mesh.
struct Source {
  enum class Kind : uint8_t { NONE, CONSTANTS, OBJECT_BUFFER };
  static constexpr uint32_t NO_REGISTER = UINT32_MAX;
  struct Other {
    uint32_t slot = 0;
    uint32_t rows = 0;  // the first 32 it reads, a bit each
  };
  Kind kind = Kind::NONE;
  bool from_camera = false;
  uint32_t slot = 0;                // the matrix's constant buffer
  uint32_t number_attribute = NO_REGISTER;  // the object's number: ATTRIBUTE<this>
  uint32_t textures = 0;            // the resource slots it declares (the first 32), a bit each
  std::vector<Other> others;
};

// What a draw's object is told apart by; `read` false: it isn't known, and the draw is taken as before.
struct Object {
  bool read = false;
  bool unsure = false;  // not read, its rows are on their way back (Unreal 4.23): the draw is this frame's alone
  bool apart = false;  // its instances are objects of their own: each a draw of its own
  Place place;
  uint32_t number_slot = UINT32_MAX;  // the vertex slot of the objects' numbers: no part of the mesh
  uint32_t vertex_slots = UINT32_MAX;  // the slots the input layout reads
  uint32_t textures = 0;
  std::optional<std::array<float, 3>> game_middle;  // its bounds' in the world, metres, where the game says it (Unreal's Primitive, row 8)
};

namespace internal {

constexpr uint32_t OBJECT_ROWS = 35;
constexpr uint32_t PLACE_ROWS = 4;
constexpr uint32_t PLACE_BYTES = PLACE_ROWS * 16;
// The constant buffers kept: those an object can have its own of (Unreal's Primitive is 560 bytes, CryEngine's 256 or 512) and those
// written by UpdateSubresource (Unreal's loose constants, a few buffers). Of each the matrix's rows, or with Engine::other_constants the
// first 32, those Source::Other tells of.
constexpr uint32_t MAX_OBJECT_BYTES = 1024;
constexpr uint32_t SHAPE_BYTES = 512;
constexpr uint32_t MAX_NUMBER_BYTES = 64 * 1024;
// The scatter's inputs are kept from the start on, twice what the last one used (half as much again a frame later when it used
// less): after a new scene the game's buffers stay megabytes large, a frame's changes are a few objects.
constexpr size_t SCATTER_BYTES = 16 * 1024;
// Objects of a whole read-back taken over in a frame.
constexpr uint32_t OBJECTS_A_FRAME = 4096;
constexpr uint32_t SCATTER_THREADS = 64;
constexpr size_t MAX_READBACKS = 32;

struct Content {
  std::vector<std::byte> bytes;  // the buffer's first
  const std::byte* mapping = nullptr;
  bool valid = false;
};
struct ObjectRow {
  std::array<float, 16> rows = {};
  uint64_t scatter = 0;  // which one wrote it
  bool valid = false;
};
struct Table {
  std::vector<ObjectRow> objects;
  uint32_t coming = 0;  // scatters being read back: what they wrote isn't known yet
  bool whole_asked = false;
};
struct Layout {
  uint32_t slots = 0;
  std::array<uint8_t, 16> attribute_slots = {};  // ATTRIBUTE<n>'s vertex slot (0xFF: none)
};

static const Engine* engine = nullptr;
// The game's writes come in from its own threads (creation) and the context's; nothing under it calls D3D11, whose creations and
// releases fire the events that take it.
static std::mutex mutex;
static std::unordered_map<uint64_t, Content> contents;
static std::unordered_map<uint64_t, Table> tables;  // by the objects' buffer
static std::unordered_map<uint64_t, Layout> layouts;
static std::unordered_map<uint32_t, Source> sources;
static uint64_t scatters = 0;  // so far
static std::atomic_bool keeps = true;  // SetWanted
static std::atomic_uint64_t copied_bytes = 0;
static std::atomic_uint32_t read_back = 0;

// The copies of a scatter's inputs, or of a whole buffer, on their way back, in the order they were made.
struct Readback {
  ComPtr<ID3D11Buffer> staging;
  uint64_t target = 0;
  uint64_t scatter = 0;  // the last one it holds
  bool whole = false;
  uint32_t objects = 0;  // the whole buffer's, else the scatter's rows
  uint32_t taken = 0;
};
static std::mutex readback_mutex;  // before `mutex`
static std::deque<Readback> readbacks;
static std::vector<ComPtr<ID3D11Buffer>> spare_staging;

// A mapped dynamic buffer is write-combined: read by streaming loads, a whole line each (plain loads take a bus read each).
__attribute__((target("sse4.1"))) inline void CopyMapped(std::byte* target, const std::byte* source, size_t bytes) {
  size_t at = 0;
  if ((reinterpret_cast<uintptr_t>(source) & 15) == 0) {
    for (; at + 16 <= bytes; at += 16) {
      _mm_storeu_si128(reinterpret_cast<__m128i*>(target + at), _mm_stream_load_si128(reinterpret_cast<__m128i*>(const_cast<std::byte*>(source + at))));
    }
  }
  std::memcpy(target + at, source + at, bytes - at);
}

inline void OnInitResource(reshade::api::device*, const reshade::api::resource_desc& desc, const reshade::api::subresource_data* initial,
                           reshade::api::resource_usage, reshade::api::resource resource) {
  if (desc.type != reshade::api::resource_type::buffer || (desc.usage & reshade::api::resource_usage::constant_buffer) == 0) return;
  const bool loose = desc.heap == reshade::api::memory_heap::gpu_only && (desc.flags & reshade::api::resource_flags::immutable) == 0;
  if (!loose && desc.buffer.size > MAX_OBJECT_BYTES) return;
  Content content = {.bytes = std::vector<std::byte>(std::min<uint64_t>(desc.buffer.size, (engine->other_constants ? SHAPE_BYTES : PLACE_BYTES)))};
  if (initial != nullptr && initial->data != nullptr) {
    std::memcpy(content.bytes.data(), initial->data, content.bytes.size());
    content.valid = true;
  }
  const std::unique_lock lock(mutex);
  contents.insert_or_assign(resource.handle, std::move(content));
}

inline void OnDestroyResource(reshade::api::device*, reshade::api::resource resource) {
  const std::unique_lock lock(mutex);
  contents.erase(resource.handle);
  tables.erase(resource.handle);
}

inline void OnMapBuffer(reshade::api::device*, reshade::api::resource resource, uint64_t offset, uint64_t, reshade::api::map_access access,
                        void** data) {
  if (access == reshade::api::map_access::read_only || data == nullptr || *data == nullptr || !keeps.load(std::memory_order_relaxed)) return;
  const std::unique_lock lock(mutex);
  if (const auto content = contents.find(resource.handle); content != contents.end()) {
    content->second.mapping = (offset == 0 ? static_cast<const std::byte*>(*data) : nullptr);
    content->second.valid = false;
  }
}

inline void OnUnmapBuffer(reshade::api::device*, reshade::api::resource resource) {
  if (!keeps.load(std::memory_order_relaxed)) return;
  const std::unique_lock lock(mutex);
  const auto found = contents.find(resource.handle);
  if (found == contents.end() || found->second.mapping == nullptr) return;
  Content& content = found->second;
  CopyMapped(content.bytes.data(), std::exchange(content.mapping, nullptr), content.bytes.size());
  content.valid = true;
  copied_bytes.fetch_add(content.bytes.size(), std::memory_order_relaxed);
}

inline bool OnUpdateBuffer(reshade::api::device*, const void* data, reshade::api::resource dest, uint64_t offset, uint64_t size) {
  const std::unique_lock lock(mutex);
  if (const auto found = contents.find(dest.handle); found != contents.end() && data != nullptr && offset < found->second.bytes.size()) {
    Content& content = found->second;
    const auto bytes = static_cast<size_t>(std::min<uint64_t>(size, content.bytes.size() - offset));
    std::memcpy(content.bytes.data() + offset, data, bytes);
    content.valid = content.valid || (offset == 0 && bytes == content.bytes.size());
  }
  return false;
}

inline bool OnUpdateBufferCommand(reshade::api::command_list*, const void* data, reshade::api::resource dest, uint64_t offset, uint64_t size) {
  return OnUpdateBuffer(nullptr, data, dest, offset, size);
}

inline void OnInitPipeline(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t count,
                           const reshade::api::pipeline_subobject* subobjects, reshade::api::pipeline pipeline) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  for (const auto& subobject : std::span(subobjects, count)) {
    if (subobject.type != reshade::api::pipeline_subobject_type::input_layout) continue;
    Layout layout;
    layout.attribute_slots.fill(0xFF);
    for (const auto& element : std::span(static_cast<const reshade::api::input_element*>(subobject.data), subobject.count)) {
      layout.slots |= 1u << std::min(element.buffer_binding, 31u);
      if (element.semantic != nullptr && std::string_view(element.semantic) == "ATTRIBUTE" && element.semantic_index < layout.attribute_slots.size()) {
        layout.attribute_slots[element.semantic_index] = static_cast<uint8_t>(element.buffer_binding);
      }
    }
    const std::unique_lock lock(mutex);
    layouts.insert_or_assign(pipeline.handle, layout);
  }
}

inline void OnDestroyPipeline(reshade::api::device*, reshade::api::pipeline pipeline) {
  const std::unique_lock lock(mutex);
  layouts.erase(pipeline.handle);
}

// One operand a component of which goes to all of an instruction's (a coordinate times an axis).
inline bool Replicated(const dxbc::Operand& operand) {
  return operand.mode == 2 || (operand.mode == 1 && operand.select == (operand.select & 3) * 0x55);
}

inline Source Analyse(std::span<const uint8_t> code) {
  constexpr uint32_t OPERAND_INPUT = 1;
  constexpr uint32_t OPERAND_CONSTANT_BUFFER = 8;
  constexpr uint32_t OP_IMAD = 35;
  const dxbc::Program program = dxbc::Read(code);
  const auto& tokens = program.tokens;
  Source source;
  if (tokens.empty()) return source;
  struct Use {
    uint32_t rows = 0;   // read, the first 32
    uint32_t axes = 0;   // of rows 0-2: multiplied by one coordinate into three components
  };
  std::array<Use, 14> buffers = {};
  uint32_t number_register = Source::NO_REGISTER;
  std::vector<dxbc::Operand> operands;
  for (size_t at = 2; at < tokens.size();) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    const size_t end = at + length;
    if (opcode == dxbc::OP_CUSTOMDATA) {
      at = end;
      continue;
    }
    // dcl_resource, dcl_resource_raw, dcl_resource_structured: their operand's slot.
    const bool resource = opcode == dxbc::OP_DCL_RESOURCE || opcode == 161 || opcode == 162;
    if (!resource && ((opcode >= dxbc::OP_DCL_RESOURCE && opcode <= dxbc::OP_DCL_GLOBAL_FLAGS) || (opcode >= 143 && opcode <= 162))) {
      at = end;
      continue;
    }
    operands.clear();
    size_t next = at + 1;
    for (uint32_t extended = tokens[at]; (extended >> 31) != 0 && next < end; ++next) extended = tokens[next];
    while (next < end) {
      dxbc::Operand operand;
      const size_t taken = dxbc::ParseOperand(tokens, next, end, &operand);
      if (taken == 0) break;
      operands.push_back(operand);
      next += taken;
      if (resource) break;
    }
    if (resource) {
      if (!operands.empty() && operands[0].index[0] < 32) {
        source.textures |= 1u << operands[0].index[0];
      }
      at = end;
      continue;
    }
    for (const dxbc::Operand& operand : operands) {
      if (operand.type != OPERAND_CONSTANT_BUFFER || operand.index[0] >= buffers.size()) continue;
      Use& use = buffers[operand.index[0]];
      if (operand.relative) {
        use.rows = UINT32_MAX;
      } else if (operand.index[1] < 32) {
        use.rows |= 1u << operand.index[1];
      }
    }
    if ((opcode == dxbc::OP_MUL || opcode == dxbc::OP_MAD) && operands.size() >= 3 && std::popcount(operands[0].select & 0xF) == 3) {
      for (size_t side = 1; side <= 2; ++side) {
        const dxbc::Operand& axis = operands[side];
        const dxbc::Operand& coordinate = operands[3 - side];
        if (axis.type == OPERAND_CONSTANT_BUFFER && !axis.relative && axis.index[0] < buffers.size() && axis.index[1] < 3 && Replicated(coordinate)
            && coordinate.type != OPERAND_CONSTANT_BUFFER) {
          buffers[axis.index[0]].axes |= 1u << axis.index[1];
        }
      }
    }
    if (opcode == dxbc::OP_IMUL || opcode == OP_IMAD) {
      const bool times_rows = std::ranges::any_of(operands, [](const dxbc::Operand& operand) {
        return operand.type == dxbc::OPERAND_IMMEDIATE && operand.values[0] == OBJECT_ROWS;
      });
      const auto input = std::ranges::find(operands, OPERAND_INPUT, &dxbc::Operand::type);
      if (times_rows && input != operands.end()) {
        number_register = input->index[0];
      }
    }
    at = end;
  }
  if (engine->matrix != nullptr) {
    const auto reflection = dxbc::ReadReflection(code);
    if (!reflection.has_value()) return source;
    for (const auto& variable : reflection->variables) {
      if (!variable.used) continue;
      if (variable.name == engine->matrix && variable.offset == 0) {
        if (const auto* binding = reflection->FindBinding(reflection->buffers[variable.buffer].name, dxbc::Reflection::KIND_CONSTANT_BUFFER);
            binding != nullptr) {
          source.kind = Source::Kind::CONSTANTS;
          source.slot = binding->slot;
        }
      } else if (engine->camera_relative != nullptr && variable.name == engine->camera_relative) {
        source.from_camera = true;
      }
    }
  } else if (dxbc::SignatureElement number; engine->scatter_shader != 0 && number_register != Source::NO_REGISTER
                                            && dxbc::FindSignatureElement(code, program, "ISGN", [&](const dxbc::SignatureElement& element, uint32_t found) {
                                                 return found == number_register && element.name == "ATTRIBUTE";
                                               }, &number)) {
    source.kind = Source::Kind::OBJECT_BUFFER;
    source.number_attribute = number.index;
    source.textures &= ~1u;
  } else if (const auto matrix = std::ranges::find_if(buffers, [](const Use& use) { return use.axes == 7 && (use.rows & 8) != 0; });
             matrix != buffers.end()) {
    source.kind = Source::Kind::CONSTANTS;
    source.slot = static_cast<uint32_t>(matrix - buffers.begin());
  }
  for (uint32_t slot = 0; engine->other_constants && slot < buffers.size(); ++slot) {
    if (buffers[slot].rows != 0 && (source.kind != Source::Kind::CONSTANTS || slot != source.slot)) {
      source.others.push_back({.slot = slot, .rows = buffers[slot].rows});
    }
  }
  return source;
}

// A scatter's inputs, or the whole of a buffer whose rows were written before: their copy on its way to the CPU. False: not made.
inline bool AskReadback(ID3D11DeviceContext* native, Readback readback, UINT bytes, const auto& copy) {
  {
    const std::unique_lock lock(readback_mutex);
    if (readbacks.size() >= MAX_READBACKS) return false;
    const auto spare = std::ranges::find_if(spare_staging, [bytes](const auto& buffer) {
      D3D11_BUFFER_DESC desc = {};
      buffer->GetDesc(&desc);
      return desc.ByteWidth >= bytes;
    });
    if (spare != spare_staging.end()) {
      readback.staging = std::move(*spare);
      spare_staging.erase(spare);
    }
  }
  if (!readback.staging) {
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    const D3D11_BUFFER_DESC desc = {.ByteWidth = std::bit_ceil(bytes), .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    if (FAILED(device->CreateBuffer(&desc, nullptr, readback.staging.GetAddressOf()))) return false;
  }
  copy(readback.staging.Get());
  const std::unique_lock lock(readback_mutex);
  readbacks.push_back(std::move(readback));
  read_back.fetch_add(1, std::memory_order_relaxed);
  return true;
}

inline uint64_t ResourceOf(ID3D11View* view) {
  ComPtr<ID3D11Resource> resource;
  if (view != nullptr) {
    view->GetResource(resource.GetAddressOf());
  }
  return reinterpret_cast<uint64_t>(resource.Get());
}

// A row `scatter` wrote, unless a later one's is here.
inline void TakeRow(Table* table, uint32_t object, uint32_t row, const float* values, uint64_t scatter) {
  if (object >= table->objects.size()) {
    table->objects.resize(std::bit_ceil(object + 1u));
  }
  ObjectRow& taken = table->objects[object];
  if (taken.scatter > scatter) return;
  std::copy_n(values, 4, taken.rows.begin() + (size_t{row} * 4));
  taken.scatter = scatter;
  taken.valid = taken.valid || row == PLACE_ROWS - 1;
}

inline void TakeScatter(Table* table, const float* values, const uint32_t* numbers, uint32_t count, uint64_t scatter) {
  constexpr uint32_t LAST_ROW = 1u << 26;
  for (uint32_t row = 0; row < count; ++row) {
    if (numbers[row] % OBJECT_ROWS < PLACE_ROWS && numbers[row] < LAST_ROW) {
      TakeRow(table, numbers[row] / OBJECT_ROWS, numbers[row] % OBJECT_ROWS, values + (size_t{row} * 4), scatter);
    }
  }
}

}  // namespace internal

// The engine's scatter of changed object rows is dispatched (`groups` of its threads): what it writes, from the copies of what the game
// put into its inputs, else read back. Not `wanted` (no rays) or without room: the buffer's rows are not known any more, and read
// whole when a draw asks for one.
inline void Scattered(ID3D11DeviceContext* native, uint32_t groups, bool wanted) {
  using namespace internal;
  constexpr UINT CONSTANTS_BYTES = 32;
  constexpr size_t COUNT_AT = 28;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> inputs;
  ComPtr<ID3D11UnorderedAccessView> output;
  ComPtr<ID3D11Buffer> constants;
  native->CSGetUnorderedAccessViews(0, 1, output.GetAddressOf());
  if (!output || groups == 0) return;
  const uint64_t target = ResourceOf(output.Get());
  const auto forget = [target] {
    const std::unique_lock lock(mutex);
    tables.erase(target);
  };
  if (!wanted) {
    forget();
    return;
  }
  native->CSGetShaderResources(0, 1, inputs[0].GetAddressOf());
  native->CSGetShaderResources(1, 1, inputs[1].GetAddressOf());
  native->CSGetConstantBuffers(0, 1, constants.GetAddressOf());
  if (!inputs[0] || !inputs[1] || !constants) return;
  std::array<ComPtr<ID3D11Buffer>, 2> buffers;
  std::array<D3D11_BUFFER_DESC, 2> descs = {};
  for (size_t input = 0; input < inputs.size(); ++input) {
    ComPtr<ID3D11Resource> resource;
    inputs[input]->GetResource(resource.GetAddressOf());
    if (FAILED(resource.As(&buffers[input]))) return;
    buffers[input]->GetDesc(&descs[input]);
  }
  constexpr std::array<size_t, 2> ROW_BYTES = {16, 4};
  const UINT room = std::min({groups * SCATTER_THREADS, descs[0].ByteWidth / 16, descs[1].ByteWidth / 4});
  uint64_t scatter = 0;
  {
    const std::unique_lock lock(mutex);
    scatter = ++scatters;
    uint32_t count = room;
    const auto counted = contents.find(reinterpret_cast<uint64_t>(constants.Get()));
    bool kept = counted != contents.end() && counted->second.valid && counted->second.bytes.size() >= CONSTANTS_BYTES;
    if (kept) {
      std::memcpy(&count, counted->second.bytes.data() + COUNT_AT, sizeof(count));
      count = std::min(count, room);
    }
    std::array<const std::byte*, 2> bytes = {};
    for (size_t input = 0; input < buffers.size(); ++input) {
      Content& content = contents[reinterpret_cast<uint64_t>(buffers[input].Get())];
      const size_t used = count * ROW_BYTES[input];
      kept = kept && content.valid && content.bytes.size() >= used;
      bytes[input] = content.bytes.data();
    }
    if (kept) {
      TakeScatter(&tables[target], reinterpret_cast<const float*>(bytes[0]), reinterpret_cast<const uint32_t*>(bytes[1]), count, scatter);
    }
    for (size_t input = 0; input < buffers.size(); ++input) {
      Content& content = contents[reinterpret_cast<uint64_t>(buffers[input].Get())];
      const size_t before = content.bytes.size();
      content.bytes.resize(std::min<size_t>(descs[input].ByteWidth, std::max({SCATTER_BYTES, count * ROW_BYTES[input] * 2, before / 2})));
      content.valid = content.valid && content.bytes.size() <= before;
    }
    if (kept) return;
  }
  const bool asked = AskReadback(native, {.target = target, .scatter = scatter, .objects = room}, CONSTANTS_BYTES + (room * 20), [&](ID3D11Buffer* staging) {
    const auto range = [](UINT bytes) { return D3D11_BOX{.left = 0, .top = 0, .front = 0, .right = bytes, .bottom = 1, .back = 1}; };
    const D3D11_BOX count = range(CONSTANTS_BYTES);
    const D3D11_BOX numbers = range(room * 4);
    const D3D11_BOX values = range(room * 16);
    native->CopySubresourceRegion(staging, 0, 0, 0, 0, constants.Get(), 0, &count);
    native->CopySubresourceRegion(staging, 0, CONSTANTS_BYTES, 0, 0, buffers[0].Get(), 0, &values);
    native->CopySubresourceRegion(staging, 0, CONSTANTS_BYTES + (room * 16), 0, 0, buffers[1].Get(), 0, &numbers);
  });
  if (!asked) {
    forget();
    return;
  }
  const std::unique_lock lock(mutex);
  ++tables[target].coming;
}

// The rows that are back from the graphics card, without a wait. Once a frame, on the immediate context's thread.
inline void TakeReadbacks(ID3D11DeviceContext* native) {
  using namespace internal;
  const std::unique_lock readback_lock(readback_mutex);
  while (!readbacks.empty()) {
    Readback& readback = readbacks.front();
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    const HRESULT result = native->Map(readback.staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
    if (result == DXGI_ERROR_WAS_STILL_DRAWING) return;
    bool done = true;
    {
      const std::unique_lock lock(mutex);
      // A buffer that went, or whose rows were given up since: nothing of it.
      const auto table = tables.find(readback.target);
      if (table != tables.end() && FAILED(result)) {
        tables.erase(table);
      } else if (table != tables.end() && !readback.whole) {
        const auto* bytes = static_cast<const std::byte*>(mapped.pData);
        const auto* values = reinterpret_cast<const float*>(bytes + 32);
        TakeScatter(&table->second, values, reinterpret_cast<const uint32_t*>(values + (size_t{readback.objects} * 4)),
                    std::min(reinterpret_cast<const uint32_t*>(bytes)[7], readback.objects), readback.scatter);
        table->second.coming -= std::min(table->second.coming, 1u);
      } else if (table != tables.end()) {
        const auto* values = static_cast<const float*>(mapped.pData);
        const uint32_t end = std::min(readback.taken + OBJECTS_A_FRAME, readback.objects);
        for (; readback.taken < end; ++readback.taken) {
          for (uint32_t row = 0; row < PLACE_ROWS; ++row) {
            TakeRow(&table->second, readback.taken, row, values + (((size_t{readback.taken} * OBJECT_ROWS) + row) * 4), readback.scatter);
          }
        }
        done = end == readback.objects;
      }
    }
    if (SUCCEEDED(result)) {
      native->Unmap(readback.staging.Get(), 0);
    }
    if (!done) return;
    if (spare_staging.size() < MAX_READBACKS) {
      spare_staging.push_back(std::move(readback.staging));
    }
    readbacks.pop_front();
  }
}

// A vertex shader's source, by its hash; null: not looked at yet (AddShader).
inline const Source* FindShader(uint32_t hash) {
  const std::unique_lock lock(internal::mutex);
  const auto found = internal::sources.find(hash);
  return (found != internal::sources.end() ? &found->second : nullptr);
}

inline const Source* AddShader(uint32_t hash, std::span<const uint8_t> code) {
  Source source = internal::Analyse(code);
  const std::unique_lock lock(internal::mutex);
  return &internal::sources.insert_or_assign(hash, std::move(source)).first->second;
}

// `key` with the 16 bytes `buffer` holds from byte `at` on (a constant register), or with their address where they aren't kept.
inline uint64_t MixConstant(uint64_t key, ID3D11Buffer* buffer, uint32_t at) {
  std::array<uint64_t, 2> values = {reinterpret_cast<uintptr_t>(buffer), at};
  {
    const std::unique_lock lock(internal::mutex);
    if (const auto content = internal::contents.find(values[0]);
        content != internal::contents.end() && content->second.valid && size_t{at} + sizeof(values) <= content->second.bytes.size()) {
      std::memcpy(values.data(), content->second.bytes.data() + at, sizeof(values));
    }
  }
  for (const uint64_t value : values) key = (key ^ value) * 1099511628211ull;
  return key;
}

// The object of the draw as bound on `native`: instances `first_instance` on, `instances` of them. `camera_position` (metres) gives the
// view's own place for a matrix that counts from it (false: not known).
inline Object ReadObject(ID3D11DeviceContext* native, ID3D11DeviceContext1* native1, const Source& source, UINT first_instance, UINT instances,
                         const auto& camera_position) {
  using namespace internal;
  Object object = {.textures = source.textures};
  if (source.kind == Source::Kind::NONE) return object;
  ComPtr<ID3D11InputLayout> bound_layout;
  native->IAGetInputLayout(bound_layout.GetAddressOf());
  std::array<ID3D11Buffer*, 14> constant_buffers = {};
  UINT constant_slots = (source.kind == Source::Kind::CONSTANTS ? source.slot + 1 : 0);
  if (!source.others.empty()) {
    constant_slots = std::max(constant_slots, source.others.back().slot + 1);
  }
  // A range of a buffer (D3D11.1) is another object's or none that is kept: not read.
  std::array<UINT, 14> first_constants = {};
  std::array<UINT, 14> constant_counts = {};
  if (constant_slots != 0 && native1 != nullptr) {
    native1->VSGetConstantBuffers1(0, constant_slots, constant_buffers.data(), first_constants.data(), constant_counts.data());
  } else if (constant_slots != 0) {
    native->VSGetConstantBuffers(0, constant_slots, constant_buffers.data());
  }
  // Only compared: the context holds them.
  for (auto* buffer : constant_buffers) {
    if (buffer != nullptr) {
      buffer->Release();
    }
  }
  if (std::ranges::any_of(first_constants, [](UINT first) { return first != 0; })) return object;
  ComPtr<ID3D11ShaderResourceView> objects_view;
  uint64_t objects_buffer = 0;
  if (source.kind == Source::Kind::OBJECT_BUFFER) {
    native->VSGetShaderResources(0, 1, objects_view.GetAddressOf());
    objects_buffer = ResourceOf(objects_view.Get());
    if (objects_buffer == 0) return object;
  }
  ComPtr<ID3D11Buffer> numbers;
  UINT stride = 0;
  UINT offset = 0;
  std::array<float, 16> rows = {};
  bool whole_wanted = false;
  uint64_t scatter = 0;
  {
    std::unique_lock lock(mutex);
    if (const auto layout = layouts.find(reinterpret_cast<uint64_t>(bound_layout.Get())); layout != layouts.end()) {
      object.vertex_slots = layout->second.slots;
      if (source.number_attribute < layout->second.attribute_slots.size() && layout->second.attribute_slots[source.number_attribute] != 0xFF) {
        object.number_slot = layout->second.attribute_slots[source.number_attribute];
      }
    }
    if (source.kind == Source::Kind::CONSTANTS) {
      const auto content = contents.find(reinterpret_cast<uint64_t>(constant_buffers[source.slot]));
      if (content == contents.end() || !content->second.valid || content->second.bytes.size() < PLACE_BYTES) return object;
      std::memcpy(rows.data(), content->second.bytes.data(), PLACE_BYTES);
      if (constexpr size_t MIDDLE_AT = 8 * 16; engine->matrix == nullptr && content->second.bytes.size() >= MIDDLE_AT + 16) {
        auto& middle = object.game_middle.emplace();
        std::memcpy(middle.data(), content->second.bytes.data() + MIDDLE_AT, sizeof(middle));
        for (float& axis : middle) axis *= engine->metres;
      }
    } else {
      if (object.number_slot == UINT32_MAX) return object;
      lock.unlock();
      native->IAGetVertexBuffers(object.number_slot, 1, numbers.GetAddressOf(), &stride, &offset);
      D3D11_BUFFER_DESC desc = {};
      if (!numbers) return object;
      numbers->GetDesc(&desc);
      lock.lock();
      const auto [content, first] = contents.try_emplace(reinterpret_cast<uint64_t>(numbers.Get()));
      if (first && desc.Usage != D3D11_USAGE_IMMUTABLE && desc.ByteWidth <= MAX_NUMBER_BYTES) {
        content->second.bytes.resize(desc.ByteWidth);  // kept from its next write on
      }
      object.unsure = !content->second.valid && !content->second.bytes.empty();
      if (!content->second.valid) return object;
      const auto number = [&](UINT instance) {
        const size_t at = offset + (size_t{stride} * (first_instance + instance));
        uint32_t value = UINT32_MAX;
        if (at + 4 <= content->second.bytes.size()) std::memcpy(&value, content->second.bytes.data() + at, 4);
        return value;
      };
      const uint32_t object_number = number(0);
      if (object_number == UINT32_MAX) return object;
      for (UINT instance = 1; instance < instances && !object.apart; ++instance) object.apart = number(instance) != object_number;
      if (object.apart) return object;
      Table& table = tables[objects_buffer];
      if (object_number < table.objects.size() && table.objects[object_number].valid) {
        rows = table.objects[object_number].rows;
        object.unsure = table.coming != 0;
      } else {
        object.unsure = true;
        whole_wanted = !std::exchange(table.whole_asked, true);
        scatter = scatters;
      }
    }
    uint64_t mixed = 14695981039346656037ull;
    for (const Source::Other& other : source.others) {
      const auto content = contents.find(reinterpret_cast<uint64_t>(constant_buffers[other.slot]));
      if (content == contents.end() || !content->second.valid) continue;  // the view's, or one too large to be an object's
      for (uint32_t left = other.rows; left != 0; left &= left - 1) {
        const size_t at = size_t{static_cast<uint32_t>(std::countr_zero(left))} * 16;
        if (at + 16 > content->second.bytes.size()) break;
        std::array<uint64_t, 2> values = {};
        std::memcpy(values.data(), content->second.bytes.data() + at, sizeof(values));
        for (const uint64_t value : values) mixed = (mixed ^ value) * 1099511628211ull;
      }
      mixed = (mixed ^ other.slot) * 1099511628211ull;
    }
    object.place.shape = mixed;
  }
  if (whole_wanted) {
    ComPtr<ID3D11Resource> resource;
    objects_view->GetResource(resource.GetAddressOf());
    if (ComPtr<ID3D11Buffer> buffer; SUCCEEDED(resource.As(&buffer))) {
      D3D11_BUFFER_DESC desc = {};
      buffer->GetDesc(&desc);
      const bool asked = AskReadback(native, {.target = objects_buffer, .scatter = scatter, .whole = true, .objects = desc.ByteWidth / 16 / OBJECT_ROWS}, desc.ByteWidth, [&](ID3D11Buffer* staging) {
        const D3D11_BOX all = {.left = 0, .top = 0, .front = 0, .right = desc.ByteWidth, .bottom = 1, .back = 1};
        native->CopySubresourceRegion(staging, 0, 0, 0, 0, buffer.Get(), 0, &all);
      });
      if (!asked) {
        // No room for it: a later draw asks again.
        const std::unique_lock lock(mutex);
        if (const auto table = tables.find(objects_buffer); table != tables.end()) {
          table->second.whole_asked = false;
        }
      }
    }
  }
  if (object.unsure) return object;
  if (engine->matrix != nullptr) {
    for (size_t row = 0; row < 3; ++row) {
      std::copy_n(rows.begin() + (row * 4), 3, object.place.axes.begin() + (row * 3));
      object.place.position[row] = rows[(row * 4) + 3] * engine->metres;
    }
    if (source.from_camera) {
      std::array<float, 3> camera = {};
      if (!camera_position(&camera)) return object;
      for (size_t axis = 0; axis < camera.size(); ++axis) object.place.position[axis] += camera[axis];
    }
  } else {
    // Its rows are what each axis becomes: the matrix's columns.
    for (size_t row = 0; row < 3; ++row) {
      for (size_t axis = 0; axis < 3; ++axis) object.place.axes[(row * 3) + axis] = rows[(axis * 4) + row];
      object.place.position[row] = rows[12 + row] * engine->metres;
    }
  }
  object.read = std::ranges::all_of(object.place.position, [](float value) { return std::isfinite(value); });
  return object;
}

// A device is going away: the buffers made on it. What stands for the game's own goes with their events.
inline void ReleaseReadbacks() {
  const std::unique_lock lock(internal::readback_mutex);
  internal::readbacks.clear();
  internal::spare_staging.clear();
  // What was on its way back never comes: the rows are read whole again.
  const std::unique_lock tables_lock(internal::mutex);
  internal::tables.clear();
}

// Whether the rays run. Without them CryEngine's mapped writes, each thing's in each frame, aren't kept; Unreal's are, it writes a standing
// thing's once.
inline void SetWanted(bool wanted) {
  const bool keeps = wanted || internal::engine == nullptr || internal::engine->matrix == nullptr;
  if (internal::keeps.exchange(keeps, std::memory_order_relaxed) || !keeps) return;
  // What was mapped before is not what was written since.
  const std::unique_lock lock(internal::mutex);
  for (auto& [buffer, content] : internal::contents) {
    content.valid = false;
    content.mapping = nullptr;
  }
}

inline void SetEngine(const Engine* engine) {
  const std::unique_lock lock(internal::mutex);
  internal::engine = engine;
  internal::sources.clear();
}

// From before the game's first buffers on: Unreal writes a standing object's constants once.
inline void Install() {
  reshade::register_event<reshade::addon_event::init_resource>(internal::OnInitResource);
  reshade::register_event<reshade::addon_event::destroy_resource>(internal::OnDestroyResource);
  reshade::register_event<reshade::addon_event::map_buffer_region>(internal::OnMapBuffer);
  reshade::register_event<reshade::addon_event::unmap_buffer_region>(internal::OnUnmapBuffer);
  reshade::register_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateBuffer);
  reshade::register_event<reshade::addon_event::update_buffer_region_command>(internal::OnUpdateBufferCommand);
  reshade::register_event<reshade::addon_event::init_pipeline>(internal::OnInitPipeline);
  reshade::register_event<reshade::addon_event::destroy_pipeline>(internal::OnDestroyPipeline);
}

inline void Uninstall() {
  reshade::unregister_event<reshade::addon_event::init_resource>(internal::OnInitResource);
  reshade::unregister_event<reshade::addon_event::destroy_resource>(internal::OnDestroyResource);
  reshade::unregister_event<reshade::addon_event::map_buffer_region>(internal::OnMapBuffer);
  reshade::unregister_event<reshade::addon_event::unmap_buffer_region>(internal::OnUnmapBuffer);
  reshade::unregister_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateBuffer);
  reshade::unregister_event<reshade::addon_event::update_buffer_region_command>(internal::OnUpdateBufferCommand);
  reshade::unregister_event<reshade::addon_event::init_pipeline>(internal::OnInitPipeline);
  reshade::unregister_event<reshade::addon_event::destroy_pipeline>(internal::OnDestroyPipeline);
}

}  // namespace twattila::object_places
