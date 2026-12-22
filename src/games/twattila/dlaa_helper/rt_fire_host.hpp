/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <cstdint>
#include <format>
#include <optional>
#include <string>

#include "./rt_neeat_host.hpp"

namespace twattila::dlaa_helper {

// The fire passes' room (rt_fire_lights.cs_6_5.hlsl): places, used or not.
struct FireBlocks {
  uint32_t triangles;
  uint32_t clusters;
  uint32_t tasks;
};

// The next frame's: twice what fire_counts says the last one wanted, so that a growing fire still fits, and with the torches
// always under NVIDIA's most lights [NV: LightsBaker.cpp:730]. Too little room leaves whole meshes to their torches.
inline FireBlocks FireRoom(uint32_t torches, uint32_t triangles_wanted, uint32_t clusters_wanted, uint32_t tasks_wanted) {
  FireBlocks blocks = {
      .triangles = std::max(4096u, 2 * triangles_wanted),
      .clusters = std::max(128u, 2 * clusters_wanted),
      .tasks = std::clamp(2 * tasks_wanted, 256u, 65535u),  // MAX_TASKS
  };
  const uint32_t room = NEEAT_MAX_LIGHTS - 1 - torches;
  const uint32_t wanted = blocks.triangles + blocks.clusters;
  if (wanted > room) {
    blocks.triangles = static_cast<uint32_t>(uint64_t{room} * blocks.triangles / wanted);
    blocks.clusters = room - blocks.triangles;
  }
  return blocks;
}

// How fast the game's burn climbs, from one burning house, for one log line: the steps a frame that the fires' light takes
// depend on it.
class FireBurnSpeed {
 public:
  // fire_counts' watched key, burn and time of each read-back, in the frames' order. Returns the line, once.
  std::optional<std::string> Take(uint32_t key, float burn, float seconds) {
    if (told_) return std::nullopt;
    // None, or a ruin, which has no way left to burn.
    if (!(burn > 0.f) || (key != watched_ && burn > 0.9f)) {
      watched_ = NONE;
      return std::nullopt;
    }
    if (key != watched_ || burn < last_burn_ || seconds < first_seconds_) {
      watched_ = key;
      first_burn_ = burn;
      last_burn_ = burn;
      first_seconds_ = seconds;
      largest_step_ = 0.f;
      return std::nullopt;
    }
    largest_step_ = std::max(largest_step_, burn - last_burn_);
    last_burn_ = burn;
    const float burnt = burn - first_burn_;
    const float passed = seconds - first_seconds_;
    if (burnt < 0.1f || !(passed > 0.f)) {
      // A halted one never gets there: another.
      if (passed > 10.f && burnt < 0.001f) watched_ = NONE;
      return std::nullopt;
    }
    told_ = true;
    watched_ = NONE;
    return std::format("fires: a house burns {:.2f} % a second (burn {:.3f} to {:.3f} in {:.1f} s of the game, at most {:.2f} % in one frame)", 100.f * burnt / passed, first_burn_, burn, passed, 100.f * largest_step_);
  }

  // The next frame's fire_watched.
  [[nodiscard]] uint32_t Watched() const { return watched_; }

 private:
  static constexpr uint32_t NONE = 0xFFFFFFFFu;  // FIRE_NO_KEY
  uint32_t watched_ = NONE;
  float first_burn_ = 0.f;
  float last_burn_ = 0.f;
  float first_seconds_ = 0.f;
  float largest_step_ = 0.f;
  bool told_ = false;
};

}  // namespace twattila::dlaa_helper
