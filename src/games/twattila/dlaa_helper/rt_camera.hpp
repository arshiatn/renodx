/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <cmath>
#include <cstddef>

namespace twattila::dlaa_helper {

// The camera of a view-projection (four rows of four): where its rows 0, 1 and 3 are zero, by Cramer's rule. Jitter does not
// move it: that is a multiple of row 3. (0, 0, 0) for a view without one.
inline std::array<float, 3> CameraAt(const float* view_projection) {
  constexpr std::array<size_t, 3> ROWS = {0, 1, 3};
  const auto determinant = [&](size_t replaced) {
    const auto at = [&](size_t row, size_t column) {
      const float* values = view_projection + (ROWS[row] * 4);
      return (column == replaced) ? -static_cast<double>(values[3]) : static_cast<double>(values[column]);
    };
    return (at(0, 0) * ((at(1, 1) * at(2, 2)) - (at(1, 2) * at(2, 1)))) - (at(0, 1) * ((at(1, 0) * at(2, 2)) - (at(1, 2) * at(2, 0))))
           + (at(0, 2) * ((at(1, 0) * at(2, 1)) - (at(1, 1) * at(2, 0))));
  };
  const double whole = determinant(3);
  std::array<float, 3> camera = {};
  for (size_t axis = 0; axis < camera.size(); ++axis) {
    camera[axis] = static_cast<float>(determinant(axis) / whole);
    if (!std::isfinite(camera[axis])) return {};
  }
  return camera;
}

}  // namespace twattila::dlaa_helper
