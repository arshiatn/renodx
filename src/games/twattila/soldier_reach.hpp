/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

// How far around the main view soldiers are drawn for the rays (Soldiers Out of View; attila64_plugin/soldiers_out_of_view.hpp
// takes the metres).
namespace twattila::soldier_reach {

// The row's places. [REF: Epic, "Hardware Ray Tracing Tips and Tricks in Unreal Engine": what is out of view is kept within a
// culling radius, 100 m by default (https://dev.epicgames.com/documentation/en-us/unreal-engine/
// hardware-ray-tracing-tips-and-tricks-in-unreal-engine)]. Epic's is a distance to the camera, this one to the view. All is
// longer than any battle map.
constexpr std::array<float, 5> METRES = {0.f, 50.f, 100.f, 200.f, 3000.f};
constexpr float DEFAULT_PLACE = 2.f;

// What of the ray scene moving draws have taken in a frame, or may take.
struct Load {
  uint32_t vertices = 0;
  uint32_t triangles = 0;
  uint32_t clusters = 0;
};
// How full the fullest of the limits is (1: full): any of the three alone leaves a draw out.
[[nodiscard]] constexpr float FullestShare(const Load& used, const Load& limits) {
  return std::max({static_cast<float>(used.vertices) / static_cast<float>(limits.vertices),
                   static_cast<float>(used.triangles) / static_cast<float>(limits.triangles),
                   static_cast<float>(used.clusters) / static_cast<float>(limits.clusters)});
}

// A frame's room for soldiers in the ray scene.
struct Room {
  float share = 0.f;      // how full the fullest of its limits is (1: full)
  float total = 0.f;      // and the fullest of all moving draws' together
  bool left_out = false;  // a moving draw found no room
};

struct State {
  float setting = 0.f;
  float reach = 0.f;
  uint32_t roomy_frames = 0;
};

// The next frame's reach in metres. `room`: the last frame's, none while the rays do not run. The soldiers in the picture come
// first: the reach goes down before the room is full, and to none at once when something was left out.
// [OURS OP-242: the shrinking and growing reach; reason: NVIDIA ranks single objects by what the rays hit, the game draws many
// soldiers in one call, seen and unseen mixed, so only how many enter can be steered]
[[nodiscard]] constexpr float Next(State* state, float setting, const std::optional<Room>& room) {
  constexpr float FULL_SHARE = 0.85f;
  constexpr float SHRINK = 0.8f;
  constexpr float LEAST_METRES = 5.f;
  constexpr float ROOMY_SHARE = 0.6f;
  constexpr uint32_t ROOMY_FRAMES = 60;
  constexpr float GROW_METRES = 2.f;
  if (!room.has_value() || setting <= 0.f) {
    *state = {};
    return 0.f;
  }
  if (state->setting != setting) {
    *state = {.setting = setting, .reach = setting};
  }
  // Grass, trees and walls can fill the scene before the soldiers fill their own part of it: no growing into that, or a draw
  // is left out for a frame each time.
  state->roomy_frames = ((!room->left_out && room->share < ROOMY_SHARE && room->total < FULL_SHARE)
                             ? std::min(state->roomy_frames + 1, ROOMY_FRAMES)
                             : 0);
  if (room->left_out) {
    state->reach = 0.f;
  } else if (room->share > FULL_SHARE) {
    state->reach *= SHRINK;
    if (state->reach < LEAST_METRES) {
      state->reach = 0.f;
    }
  } else if (state->roomy_frames == ROOMY_FRAMES) {
    state->reach = std::min(state->reach + GROW_METRES, setting);
  }
  return state->reach;
}

}  // namespace twattila::soldier_reach
