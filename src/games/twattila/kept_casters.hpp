/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "./dlaa_bridge.h"

// What was placed in the rays and is out of the view now: how long it stays (rt_core.hpp Settings::keep_seen_casters and
// casters_out_of_view). The rule itself is the helper's (dlaa_helper/rt_place.cs_6_5.hlsl), RTX Remix's: outside the view
// kept, in view and no longer drawn gone. Here are the limits it runs within, as one number of frames for both sides.
// Pure: numbers in, numbers out (test/tw_kept_casters).
namespace twattila::kept_casters {

// Placed still meshes are placed every 4th frame (rt_core.hpp PLACE_TURNS): two turns, the helper's KEPT_IN_VIEW_FRAMES. One
// not drawn for longer is unseen.
constexpr uint64_t UNSEEN_FRAMES = 8;
constexpr uint32_t KEPT_FOREVER = 0xFFFFFF;  // rt_place's frames wrap there
// The helper's own time for placed instances without this (rt_d3d12.hpp RECENT_FRAMES).
constexpr uint64_t RECENT_FRAMES = 300;
constexpr uint32_t NO_SLICE = UINT32_MAX;

struct Mesh {
  uint64_t frame = 0;  // last drawn
  uint32_t triangles = 0;
  uint32_t corners = 0;         // alpha-tested ones; 0: solid
  uint32_t slice = NO_SLICE;    // its opacity mask's place in the atlas
  bool grass = false;           // in no limit: few meshes, their instances last UNSEEN_FRAMES (rt_place GRASS_KEPT_FRAMES)
};

// [OURS: RTX Remix has one limit, a number of instances (rtx_options.h:668), RTXPT no fixed room. Instances are
// not counted: the helper's room for them grows (rt_d3d12.hpp placed_growing_). Its rooms for still meshes are fixed (STATIC_*),
// so the kept ones stop at three quarters of each, a quarter left for what the frame draws new; of the atlas's slices, a quarter
// at most is for masks nobody sees. The same for every card so far: about 0.75 GB when full. R-430 lowers them here, on the
// add-on's side, when the card is full: the helper alone would drop meshes that the add-on still knows.]
struct Limits {
  uint64_t triangles = 6u << 20;
  size_t meshes = 12288;
  uint64_t corners = UINT64_MAX;
  size_t slices = SIZE_MAX;
};
constexpr Limits OLD_LIMITS = {};  // Warhammer III's two
constexpr Limits SEEN_LIMITS = {.corners = 6u << 20, .slices = dlaa_bridge::RT_ATLAS_SLICES / 4};

enum Limit : size_t { LIMIT_TRIANGLES,
                      LIMIT_MESHES,
                      LIMIT_CORNERS,
                      LIMIT_SLICES,
                      LIMIT_COUNT };
constexpr std::array<const char*, LIMIT_COUNT> LIMIT_NAMES = {"triangles", "meshes", "leaf corners", "leaf masks"};

struct Kept {
  uint32_t frames = KEPT_FOREVER;  // a mesh not drawn for longer goes, here and in the helper
  Limit limit = LIMIT_COUNT;       // the first that is full (LIMIT_COUNT: none), and the meshes it lets go
  size_t cut = 0;
  // Of those that stay, the unseen: how many, their triangles and corners, and the slices only they hold.
  size_t unseen = 0;
  uint64_t unseen_triangles = 0;
  uint64_t unseen_corners = 0;
  size_t unseen_slices = 0;
};

// The newest `meshes` (put in that order) that fit in `limits`: the oldest go first.
[[nodiscard]] inline Kept Fit(std::vector<Mesh>* meshes, uint64_t frame, const Limits& limits) {
  std::ranges::sort(*meshes, std::ranges::greater{}, &Mesh::frame);
  Kept kept;
  uint64_t triangles = 0;
  uint64_t corners = 0;
  size_t counted = 0;
  std::bitset<dlaa_bridge::RT_ATLAS_SLICES> held;
  for (size_t index = 0; index < meshes->size(); ++index) {
    const Mesh& mesh = (*meshes)[index];
    if (mesh.grass) continue;
    const bool unseen = mesh.frame + UNSEEN_FRAMES < frame;
    const bool new_slice = mesh.slice != NO_SLICE && !held.test(mesh.slice);
    triangles += mesh.triangles;
    corners += mesh.corners;
    ++counted;
    if (triangles > limits.triangles) {
      kept.limit = LIMIT_TRIANGLES;
    } else if (counted > limits.meshes) {
      kept.limit = LIMIT_MESHES;
    } else if (corners > limits.corners) {
      kept.limit = LIMIT_CORNERS;
    } else if (unseen && new_slice && kept.unseen_slices == limits.slices) {
      kept.limit = LIMIT_SLICES;
    }
    if (kept.limit != LIMIT_COUNT) {
      kept.frames = static_cast<uint32_t>(std::max(frame - mesh.frame, UNSEEN_FRAMES));
      kept.cut = static_cast<size_t>(std::ranges::count(meshes->begin() + static_cast<std::ptrdiff_t>(index), meshes->end(), false, &Mesh::grass));
      break;
    }
    if (new_slice) {
      held.set(mesh.slice);
    }
    if (unseen) {
      ++kept.unseen;
      kept.unseen_triangles += mesh.triangles;
      kept.unseen_corners += mesh.corners;
      kept.unseen_slices += (new_slice ? 1u : 0u);
    }
  }
  return kept;
}

// `wanted` leaves of this frame found no slice of the atlas: how long a mesh may be unseen in this one request, so that as
// many slices come free after it (KEPT_FOREVER: none has to go, or none holds one). First the slices no mesh holds and no
// draw uses any more. By a slice's last use, not a mesh's: a mask other meshes still use brings nothing. `in_use`: the slices
// with a mask; `fixed`: those held by what this number does not let go.
[[nodiscard]] inline uint32_t FramesForSlices(std::span<const Mesh> meshes, std::span<const uint64_t, dlaa_bridge::RT_ATLAS_SLICES> slice_used,
                                              const std::bitset<dlaa_bridge::RT_ATLAS_SLICES>& in_use,
                                              const std::bitset<dlaa_bridge::RT_ATLAS_SLICES>& fixed, size_t wanted, uint64_t frame) {
  std::bitset<dlaa_bridge::RT_ATLAS_SLICES> placed;
  std::array<uint64_t, dlaa_bridge::RT_ATLAS_SLICES> last = {};
  std::ranges::copy(slice_used, last.begin());
  for (const Mesh& mesh : meshes) {
    if (mesh.slice == NO_SLICE) continue;
    placed.set(mesh.slice);
    last[mesh.slice] = std::max(last[mesh.slice], mesh.frame);
  }
  std::vector<uint64_t> unseen;
  size_t idle = 0;
  for (uint32_t slice = 0; slice < dlaa_bridge::RT_ATLAS_SLICES; ++slice) {
    if (!in_use.test(slice) || fixed.test(slice) || last[slice] + UNSEEN_FRAMES >= frame) continue;
    if (placed.test(slice)) {
      unseen.push_back(last[slice]);
    } else {
      ++idle;
    }
  }
  if (unseen.empty() || wanted <= idle) return KEPT_FOREVER;
  std::ranges::sort(unseen);
  return static_cast<uint32_t>(std::min<uint64_t>(frame - unseen[std::min(wanted - idle, unseen.size()) - 1] - 1, KEPT_FOREVER));
}

// A load the loading screen's rule missed (rt_core.hpp Host::scene_release counts presents in front alone; the game may load
// behind another window): the scene came back after `gone_ms` without one. Long enough, and whatever was last drawn before
// that goes: at once what was unseen for more than RECENT_FRAMES, the rest when it is. An alt-tab is not told from it (the helper lets its scene go
// after 10 s without a trace anyway).
class SceneReturn {
 public:
  // Every present, `drawn` with the scene; `released`: the loading screen's rule forgot the scene in this gap.
  void Present(bool drawn, uint64_t frame, uint64_t gone_ms, uint64_t limit_ms, bool released) {
    if (!drawn) {
      missed_ = true;
      return;
    }
    if (released) {
      since_ = 0;
    } else if (missed_ && gone_ms > limit_ms) {
      since_ = frame;
    }
    missed_ = false;
  }

  // `frames` of a limit, or less: nothing from before the scene came back.
  [[nodiscard]] uint32_t Frames(uint32_t frames, uint64_t frame) const {
    if (since_ == 0) return frames;
    return static_cast<uint32_t>(std::min<uint64_t>(frames, std::max(frame - since_, RECENT_FRAMES)));
  }

 private:
  uint64_t since_ = 0;  // the frame it came back in (0: no such gap)
  bool missed_ = false;
};

}  // namespace twattila::kept_casters
