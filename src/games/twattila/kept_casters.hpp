/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// What was placed in the rays and is out of the view now: how long it stays (rt_core.hpp Settings::keep_seen_casters and
// casters_out_of_view). The rule itself is the helper's (dlaa_helper/rt_place.cs_6_5.hlsl), RTX Remix's: outside the view
// kept, in view and no longer drawn gone. Here are the limits it runs within, as one number of frames for both sides.
// Pure: numbers in, numbers out (test/tw_kept_casters).
namespace twattila::kept_casters {

// Placed still meshes are placed every 4th frame (rt_core.hpp PLACE_TURNS): two turns, the helper's KEPT_IN_VIEW_FRAMES. One
// not drawn for longer is unseen.
constexpr uint64_t UNSEEN_FRAMES = 8;
constexpr uint32_t KEPT_FOREVER = 0xFFFFFF;  // more than rt_place's frames count (rt_fade_word.hlsli: 23 bits)
// The helper's own time for placed instances without this (rt_d3d12.hpp RECENT_FRAMES).
constexpr uint64_t RECENT_FRAMES = 300;

struct Mesh {
  uint64_t frame = 0;  // last drawn
  uint32_t triangles = 0;
  uint32_t corners = 0;         // alpha-tested ones; 0: solid
  bool grass = false;           // in no limit: few meshes, their instances last UNSEEN_FRAMES (rt_place GRASS_KEPT_FRAMES)
};

// [OURS: RTX Remix has one limit, a number of instances (rtx_options.h:668), RTXPT no fixed room. The number of instances is the
// helper's (rt_d3d12.hpp too_many: only it can count them). Its rooms for still meshes are fixed (STATIC_*),
// so the kept ones stop at three quarters of each, a quarter left for what the frame draws new. The same for every card so far: about 0.75 GB when full. R-430 lowers them here, on the
// add-on's side, when the card is full: the helper alone would drop meshes that the add-on still knows.]
struct Limits {
  uint64_t triangles = 6u << 20;
  size_t meshes = 12288;
  uint64_t corners = UINT64_MAX;
};
constexpr Limits OLD_LIMITS = {};  // Warhammer III's two
constexpr Limits SEEN_LIMITS = {.corners = 6u << 20};

enum Limit : size_t { LIMIT_TRIANGLES,
                      LIMIT_MESHES,
                      LIMIT_CORNERS,
                      LIMIT_COUNT };
constexpr std::array<const char*, LIMIT_COUNT> LIMIT_NAMES = {"triangles", "meshes", "leaf corners"};

struct Kept {
  uint32_t frames = KEPT_FOREVER;  // a mesh not drawn for longer goes, here and in the helper
  Limit limit = LIMIT_COUNT;       // the first that is full (LIMIT_COUNT: none), and the meshes it lets go
  size_t cut = 0;
  // Of those that stay, the unseen: how many, their triangles and corners.
  size_t unseen = 0;
  uint64_t unseen_triangles = 0;
  uint64_t unseen_corners = 0;
};

// The newest `meshes` (put in that order) that fit in `limits`: the oldest go first.
[[nodiscard]] inline Kept Fit(std::vector<Mesh>* meshes, uint64_t frame, const Limits& limits) {
  std::ranges::sort(*meshes, std::ranges::greater{}, &Mesh::frame);
  Kept kept;
  uint64_t triangles = 0;
  uint64_t corners = 0;
  size_t counted = 0;
  for (size_t index = 0; index < meshes->size(); ++index) {
    const Mesh& mesh = (*meshes)[index];
    if (mesh.grass) continue;
    const bool unseen = mesh.frame + UNSEEN_FRAMES < frame;
    triangles += mesh.triangles;
    corners += mesh.corners;
    ++counted;
    if (triangles > limits.triangles) {
      kept.limit = LIMIT_TRIANGLES;
    } else if (counted > limits.meshes) {
      kept.limit = LIMIT_MESHES;
    } else if (corners > limits.corners) {
      kept.limit = LIMIT_CORNERS;
    }
    if (kept.limit != LIMIT_COUNT) {
      kept.frames = static_cast<uint32_t>(std::max(frame - mesh.frame, UNSEEN_FRAMES));
      kept.cut = static_cast<size_t>(std::ranges::count(meshes->begin() + static_cast<std::ptrdiff_t>(index), meshes->end(), false, &Mesh::grass));
      break;
    }
    if (unseen) {
      ++kept.unseen;
      kept.unseen_triangles += mesh.triangles;
      kept.unseen_corners += mesh.corners;
    }
  }
  return kept;
}

// What still meshes wait for, less what is free or on its way back.
struct Missing {
  uint64_t meshes = 0;
  uint64_t triangles = 0;
  uint64_t corners = 0;
};
// What was last drawn before this frame has to go, so that `missing` comes free: the least recently drawn first, never one seen within
// UNSEEN_FRAMES (0: nothing is missing) [NV: dxvk-remix rtx_opacity_micromap_manager.cpp:2054, :2571-2610; her least age is 900 frames, for
// a micromap only saves time: here a mesh in view would be missing].
[[nodiscard]] inline uint64_t DrawnBeforeForRoom(std::vector<Mesh>* meshes, const Missing& missing, uint64_t frame) {
  if (missing.meshes == 0 && missing.triangles == 0 && missing.corners == 0) return 0;
  std::ranges::sort(*meshes, {}, &Mesh::frame);
  Missing freed;
  for (const Mesh& mesh : *meshes) {
    if (mesh.frame + UNSEEN_FRAMES >= frame) break;
    ++freed.meshes;
    freed.triangles += mesh.triangles;
    freed.corners += mesh.corners;
    if (freed.meshes >= missing.meshes && freed.triangles >= missing.triangles && freed.corners >= missing.corners) return mesh.frame + 1;
  }
  return frame - UNSEEN_FRAMES;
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
