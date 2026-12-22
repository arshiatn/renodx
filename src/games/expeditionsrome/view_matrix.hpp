/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <cstddef>
#include <span>

namespace expeditionsrome::dlss {

constexpr double CENTIMETRES = 100.0;

// Unreal's WorldToClip (four rows, row vectors, centimetres) as rows acting on positions in metres that give clip w, the view
// depth, in metres too: one factor over the whole matrix, so the same projection. NRD runs only for a view whose row 3 has
// length 1 (dlaa_helper/nrd_d3d12.hpp RigidView), and the helper takes clip w as a distance. Its own header for
// tests/camera_metres.cpp.
inline std::array<float, 16> ViewProjectionInMetres(std::span<const std::array<float, 4>, 4> world_to_clip) {
  std::array<float, 16> view_projection = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      view_projection[(row * 4) + column] = static_cast<float>(world_to_clip[column][row] / (column < 3 ? 1.0 : CENTIMETRES));
    }
  }
  return view_projection;
}

}  // namespace expeditionsrome::dlss
