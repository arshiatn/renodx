/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

namespace twattila::dlaa_helper {

// Where three planes meet, by Cramer's rule. Not finite: nowhere.
inline std::array<double, 3> MeetingOf(const std::array<std::array<double, 4>, 3>& planes) {
  const auto determinant = [&](size_t replaced) {
    const auto at = [&](size_t row, size_t column) { return (column == replaced) ? -planes[row][3] : planes[row][column]; };
    return (at(0, 0) * ((at(1, 1) * at(2, 2)) - (at(1, 2) * at(2, 1)))) - (at(0, 1) * ((at(1, 0) * at(2, 2)) - (at(1, 2) * at(2, 0))))
           + (at(0, 2) * ((at(1, 0) * at(2, 1)) - (at(1, 1) * at(2, 0))));
  };
  const double whole = determinant(3);
  return {determinant(0) / whole, determinant(1) / whole, determinant(2) / whole};
}

// The camera of a view-projection (four rows of four): where its rows 0, 1 and 3 are zero. Jitter does not move it: that is a multiple of
// row 3. (0, 0, 0) for a view without one.
inline std::array<float, 3> CameraAt(const float* view_projection) {
  std::array<std::array<double, 4>, 3> planes;
  for (size_t plane = 0; plane < planes.size(); ++plane) {
    std::copy_n(view_projection + (std::array{0, 1, 3}[plane] * 4), 4, planes[plane].begin());
  }
  const std::array<double, 3> meeting = MeetingOf(planes);
  std::array<float, 3> camera = {};
  for (size_t axis = 0; axis < camera.size(); ++axis) {
    camera[axis] = static_cast<float>(meeting[axis]);
    if (!std::isfinite(camera[axis])) return {};
  }
  return camera;
}

// How far the view reaches from its `camera`: to the farther of its near and far planes' centres (the largest float with an infinite far plane), as
// rt_core.hpp's skies had it.
inline float ReachFrom(const float* view_projection, const std::array<float, 3>& camera) {
  float reach = 0.f;
  for (const double depth : {0.0, 1.0}) {
    std::array<std::array<double, 4>, 3> planes;
    for (size_t column = 0; column < 4; ++column) {
      planes[0][column] = view_projection[column];
      planes[1][column] = view_projection[4 + column];
      planes[2][column] = view_projection[8 + column] - (depth * view_projection[12 + column]);
    }
    const std::array<double, 3> centre = MeetingOf(planes);
    const auto distance = static_cast<float>(std::hypot(centre[0] - camera[0], centre[1] - camera[1], centre[2] - camera[2]));
    reach = std::max(reach, std::isfinite(distance) ? distance : std::numeric_limits<float>::max());
  }
  return reach;
}

}  // namespace twattila::dlaa_helper
