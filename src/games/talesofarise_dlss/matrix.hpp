/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <utility>

// Matrix helpers shared by the DLSS addons (Ray Reconstruction's and frame generation's camera, ray tracing's cameras).
namespace talesofarise::dlss {

// Unreal's unit, a centimetre.
constexpr float METRES_PER_UNIT = 0.01f;

// A camera matrix in Unreal's centimetres (row-major, row vectors: world to view, or a perspective view to clip) as the
// same camera's in metres. Only row 3 holds a length: the view's translation, the projection's near plane. Clip w stays
// the view depth, so in metres too.
inline std::array<float, 16> InMetres(std::array<float, 16> matrix) {
  for (size_t column = 0; column < 3; ++column) matrix[12 + column] *= METRES_PER_UNIT;
  return matrix;
}

// Unreal's WorldToClip (four rows, row vectors, centimetres; with `translation`, its PreViewTranslation, its
// TranslatedWorldToClip) as rows acting on positions in metres that give clip w, the view depth, in metres too. NRD runs only
// for a view whose row 3 has length 1 (dlaa_helper/nrd_d3d12.hpp RigidView).
inline std::array<float, 16> ViewProjectionInMetres(std::span<const std::array<float, 4>, 4> to_clip, const std::array<float, 4>& translation = {}) {
  std::array<float, 16> view_projection = {};
  for (size_t row = 0; row < 4; ++row) {
    double offset = to_clip[3][row];
    for (size_t column = 0; column < 3; ++column) {
      view_projection[(row * 4) + column] = to_clip[column][row];
      offset += static_cast<double>(translation[column]) * to_clip[column][row];
    }
    view_projection[(row * 4) + 3] = static_cast<float>(offset / 100.);
  }
  return view_projection;
}

}  // namespace talesofarise::dlss

namespace talesofarise::frame_generation {

// A 4 x 4 matrix's inverse (row-major): Gauss-Jordan with partial pivoting, in doubles.
inline std::array<float, 16> Inverse(const std::array<float, 16>& matrix) {
  std::array<std::array<double, 8>, 4> rows = {};
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) rows[row][column] = matrix[(row * 4) + column];
    rows[row][4 + row] = 1.;
  }
  for (int column = 0; column < 4; ++column) {
    int pivot = column;
    for (int row = column + 1; row < 4; ++row) {
      if (std::abs(rows[row][column]) > std::abs(rows[pivot][column])) pivot = row;
    }
    std::swap(rows[pivot], rows[column]);
    const double scale = (rows[column][column] != 0. ? 1. / rows[column][column] : 0.);
    for (double& value : rows[column]) value *= scale;
    for (int row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double factor = rows[row][column];
      for (int index = 0; index < 8; ++index) rows[row][index] -= factor * rows[column][index];
    }
  }
  std::array<float, 16> result = {};
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) result[(row * 4) + column] = static_cast<float>(rows[row][4 + column]);
  }
  return result;
}

}  // namespace talesofarise::frame_generation
