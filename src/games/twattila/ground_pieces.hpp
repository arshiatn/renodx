/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

#include <gtl/phmap.hpp>

#include "./attila64_plugin/plugin_block.h"

// Attila's ground out of view: which meshes of its tiles are kept for the rays, and which of them a request names (plain C++, no D3D:
// rt_core.hpp CaptureGround and Trace). NVIDIA's form: a still thing is one structure, built once and kept; what the game stops drawing
// outside its view stays, what moved when it was last seen does not [NV: dxvk-remix rtx_draw_call_tracker.cpp:563-598].
//
// The game lifts the ground with its flat distance to the camera, from 20 to 30 m. So a mesh with a corner nearer than that deforms with
// the camera and is captured every frame; one farther off has the whole lift at every corner and is still: a piece.
namespace twattila::ground_pieces {

using attila64_plugin::GroundTile;

inline constexpr float STILL_FROM = 32.f;  // metres; 2 of them margin

// The tiles of the ground draws that come next on this thread, those drawn taken off the front (Callbacks::ground_tiles).
inline thread_local std::span<const GroundTile> next_tiles;

// A mesh's own box on the map.
struct Box {
  float low_x = 0.f;
  float low_z = 0.f;
  float high_x = 0.f;
  float high_z = 0.f;

  // Seen from (x, z). A box without an end, or one that is no number, never is.
  [[nodiscard]] bool Still(float x, float z) const {
    const float apart_x = std::max({low_x - x, x - high_x, 0.f});
    const float apart_z = std::max({low_z - z, z - high_z, 0.f});
    return (apart_x * apart_x) + (apart_z * apart_z) >= STILL_FROM * STILL_FROM;
  }
};

struct Piece {
  uint64_t key = 0;  // Runtime::known's
  Box box;
  uint32_t triangles = 0;
};

struct Scene {
  // A tile of the game's: the last frame that drew it, and all pieces that frame drew. The game draws all meshes of a tile or none.
  struct Place {
    uint64_t frame = 0;
    std::vector<Piece> pieces;
  };
  gtl::flat_hash_map<uint32_t, Place> places;  // by the tile's number: two tiles can stand at one place with the same rows
  uint64_t frame = UINT64_MAX;
  gtl::flat_hash_set<uint64_t> parts;  // drawn in `frame`
  uint32_t named = 0;                  // by the last request

  // The mesh `part` of tile `tile` is drawn in frame `now`: the first time in it? A pass more over the same mesh is nothing new
  // [NV: dxvk-remix rtx_draw_call_tracker.cpp:237-250].
  [[nodiscard]] bool Drawn(uint64_t now, uint32_t tile, uint64_t part) {
    if (frame != now) {
      frame = now;
      parts.clear();
    }
    if (!parts.insert(part).second) return false;
    if (Place& place = places[tile]; place.frame != now) {
      place.frame = now;
      place.pieces.clear();
    }
    return true;
  }

  // `name(key)` for each piece out of view in frame `now`: its tile was not drawn, and it is still seen from (x, z).
  template <typename Name>
  void NameOutOfView(uint64_t now, float x, float z, const Name& name) const {
    for (const auto& [tile, place] : places) {
      if (place.frame == now) continue;
      for (const Piece& piece : place.pieces) {
        if (piece.box.Still(x, z)) {
          name(piece.key);
        }
      }
    }
  }
};

}  // namespace twattila::ground_pieces
