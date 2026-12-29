/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Which side of its triangles a draw shows, as a ray from the same camera must be told it: DXR calls the clockwise side of a triangle the front in
// a left-handed world (DirectX-Specs Raytracing.md, D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_FRONT_COUNTERCLOCKWISE), D3D11 the clockwise one in its
// picture, and a view-projection that mirrors the world turns one into the other [NV: godot_nvidia 49a825d render_raytracing.cpp:5024-5038 has the
// material's cull mode, the mirror and the determinant in the instance's flags].

#pragma once

#include <d3d11.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <utility>

namespace twattila::drawn_side {

enum class Side : uint8_t {
  CLOCKWISE,
  COUNTER_CLOCKWISE,
  BOTH,
};

// `clip_to_world`: its four rows (frame_history.hpp Inverse), a clip position's z in any form that is linear in the game's z and w with the same
// share of z. The view-projection's x, y and w rows over the world's axes turn a triangle's corners around if their determinant is below 0, and that
// is minus one element of the inverse over the inverse's determinant (Jacobi's rule for minors).
inline Side Of(const D3D11_RASTERIZER_DESC& rasterizer, std::span<const float, 16> clip_to_world) {
  if (rasterizer.CullMode == D3D11_CULL_NONE) return Side::BOTH;
  std::array<std::array<double, 4>, 4> rows;
  for (size_t element = 0; element < 16; ++element) rows[element / 4][element % 4] = clip_to_world[element];
  double determinant = 1.;
  for (size_t column = 0; column < 4; ++column) {
    size_t pivot = column;
    for (size_t row = column + 1; row < 4; ++row) {
      if (std::abs(rows[row][column]) > std::abs(rows[pivot][column])) {
        pivot = row;
      }
    }
    if (pivot != column) {
      std::swap(rows[pivot], rows[column]);
      determinant = -determinant;
    }
    determinant *= rows[column][column];
    if (determinant == 0.) break;
    for (size_t row = column + 1; row < 4; ++row) {
      const double share = rows[row][column] / rows[column][column];
      for (size_t rest = column; rest < 4; ++rest) rows[row][rest] -= share * rows[column][rest];
    }
  }
  const bool mirrored = clip_to_world[14] * determinant > 0.;
  const bool front_counter_clockwise = (rasterizer.FrontCounterClockwise != FALSE) != mirrored;
  const bool front_drawn = rasterizer.CullMode == D3D11_CULL_BACK;
  return (front_counter_clockwise == front_drawn) ? Side::COUNTER_CLOCKWISE : Side::CLOCKWISE;
}

}  // namespace twattila::drawn_side
