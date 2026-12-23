/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The ground's and the still meshes' part of body_map (rt_body_map.h): the processor puts their instances into the TLAS itself.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>
#include <vector>

#include "./rt_body_map.h"

namespace twattila::dlaa_helper {

// Where a mesh's instances stood in a scene: `scene` counts the scenes (0: in none), `record` is new at each build of the mesh.
struct MeshPlaces {
  uint32_t scene = 0;
  uint32_t first = 0;
  uint32_t count = 0;
  uint32_t record = 0;
  uint32_t triangles = 0;
};

// The mesh is at `now` in this scene, `places` is where it was last: its instances paired in their order, those that both scenes have,
// where it was in the scene just before with the triangles of today. `pairs`: {last -> this, this -> last} a place in the TLAS.
inline void PairMeshPlaces(const MeshPlaces& now, MeshPlaces* places, std::vector<std::array<uint32_t, 2>>* pairs) {
  const MeshPlaces last = std::exchange(*places, now);
  const bool same = last.scene + 1 == now.scene && last.record == now.record && last.triangles == now.triangles;
  const uint32_t both = (same ? std::min(last.count, now.count) : 0u);
  pairs->resize(std::max(pairs->size(), size_t{std::max(now.first, last.first)} + both), {BODY_NONE, BODY_NONE});
  for (uint32_t instance = 0; instance < both; ++instance) {
    (*pairs)[last.first + instance][0] = now.first + instance;
    (*pairs)[now.first + instance][1] = last.first + instance;
  }
}

}  // namespace twattila::dlaa_helper
