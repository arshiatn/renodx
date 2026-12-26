/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <dxgiformat.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

// The game's grass meshes hold every blade twice, front and back, for a draw that culls. Here: a mesh as its draws name it, and its
// index list with each blade once, for a draw that shows both faces (grass_once.hpp).
namespace twattila::grass_picture {

// A draw's mesh: its indices and, for grass, the vertices they read (`vertices` null: any mesh by its indices alone).
struct Mesh {
  const void* index_buffer = nullptr;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  uint32_t index_offset = 0;
  uint32_t first_index = 0;
  uint32_t index_count = 0;
  const void* vertices = nullptr;
  uint32_t stride = 0;
  uint32_t offset = 0;
  int32_t base_vertex = 0;

  // The ray tracing's name of it (rt_core.hpp's cluster sets).
  [[nodiscard]] uint64_t Key() const {
    uint64_t key = 14695981039346656037ull;
    const auto mix = [&key](uint64_t value) { key = (key ^ value) * 1099511628211ull; };
    mix(reinterpret_cast<uintptr_t>(index_buffer));
    mix((uint64_t{static_cast<uint32_t>(format)} << 32) | index_offset);
    mix(first_index);
    mix(index_count);
    if (vertices != nullptr) {
      mix(reinterpret_cast<uintptr_t>(vertices));
      mix((uint64_t{stride} << 32) | offset);
      mix(static_cast<uint32_t>(base_vertex));
    }
    return key;
  }
};

// The vertex's second normal: 4 bytes that no pixel shader of the grass reads, the one thing in which a blade's two sides may differ.
constexpr uint32_t SECOND_NORMAL_BYTES = 4;

// Each blade once: of the triangles over the same three corners in two windings those of the first authored winding stay, in the game's
// order, their corners as authored. `vertices` from vertex `lowest` on, `stride` bytes each. Empty, the game's own list stays: a triangle
// without as many of the other winding (a culled draw shows it from one side alone), no `second_normal` and sides that differ, or
// nothing to take out.
// [NV: Falcor 2 897e64223 src/falcor2/importers/importer_types.cpp:992-1022, 1057-1154: triangles by their corners' whole content, those
// of the other winding out, the mesh then double-sided.] A mesh with a single-sided blade is refused whole: without culling it would show
// what the game does not.
[[nodiscard]] inline std::vector<uint32_t> Once(std::span<const uint32_t> indices, std::span<const uint8_t> vertices, uint32_t lowest, uint32_t stride,
                                                std::optional<uint32_t> second_normal) {
  std::unordered_map<std::string, uint32_t> numbers;
  std::unordered_map<uint32_t, uint32_t> number_of;  // a vertex's content
  const auto number = [&](uint32_t vertex) {
    const auto [known, added] = number_of.try_emplace(vertex, 0u);
    if (added) {
      std::string content(reinterpret_cast<const char*>(vertices.data()) + (size_t{vertex - lowest} * stride), stride);
      if (second_normal.has_value()) {
        std::memset(content.data() + *second_normal, 0, SECOND_NORMAL_BYTES);
      }
      known->second = numbers.try_emplace(std::move(content), static_cast<uint32_t>(numbers.size())).first->second;
    }
    return known->second;
  };
  struct Triangle {
    std::array<uint32_t, 3> corners = {};  // sorted
    bool odd = false;                      // its winding
    bool flat = false;                     // two corners in one: drawn as nothing
  };
  struct Sides {
    std::array<uint32_t, 2> count = {};
    bool first = false;
  };
  std::vector<Triangle> triangles;
  triangles.reserve(indices.size() / 3);
  std::map<std::array<uint32_t, 3>, Sides> sides;
  for (size_t at = 0; at + 2 < indices.size(); at += 3) {
    Triangle triangle = {.corners = {number(indices[at]), number(indices[at + 1]), number(indices[at + 2])}};
    auto& corners = triangle.corners;
    triangle.odd = ((corners[0] > corners[1]) != (corners[0] > corners[2])) != (corners[1] > corners[2]);
    std::ranges::sort(corners);
    triangle.flat = corners[0] == corners[1] || corners[1] == corners[2];
    if (!triangle.flat) {
      ++sides.try_emplace(corners, Sides{.first = triangle.odd}).first->second.count[triangle.odd ? 1 : 0];
    }
    triangles.push_back(triangle);
  }
  if (sides.empty() || std::ranges::any_of(sides, [](const auto& entry) { return entry.second.count[0] != entry.second.count[1]; })) return {};
  std::vector<uint32_t> kept;
  kept.reserve(indices.size() / 2);
  for (size_t index = 0; index < triangles.size(); ++index) {
    const Triangle& triangle = triangles[index];
    if (triangle.flat || triangle.odd != sides.at(triangle.corners).first) continue;
    kept.insert(kept.end(), &indices[index * 3], &indices[index * 3] + 3);
  }
  return kept;
}

}  // namespace twattila::grass_picture
