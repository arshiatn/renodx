/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <cstdint>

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

}  // namespace twattila::dlaa_helper
