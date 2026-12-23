/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <utility>

// The camera's matrices from this frame's eye, for the add-on (frame_history.hpp) and the helper: plain C++.
namespace twattila::frame_history {

// A camera's view-projection rows (they act on column vectors) for places from `eye`: their last elements what they give
// there, in doubles. With both frames' rows from this frame's eye the motion between them stays what it is, and no sum holds a
// number the size of the map for float32 to round [REF: Streamline 2.14.16 sl_matrix_helpers.h:135-170, NVIDIA's
// calcCameraToPrevCamera: both cameras moved by the current one's place, "to avoid precision issues"].
inline std::array<double, 16> RowsFromEye(const std::array<float, 16>& rows, std::span<const float, 3> eye) {
  std::array<double, 16> from_eye;
  std::ranges::copy(rows, from_eye.begin());
  for (size_t row = 0; row < rows.size(); row += 4) {
    for (size_t axis = 0; axis < eye.size(); ++axis) {
      from_eye[row + 3] += from_eye[row + axis] * eye[axis];
    }
  }
  return from_eye;
}

}  // namespace twattila::frame_history

namespace twattila::dlaa_helper {

// Gauss-Jordan with partial pivoting, in doubles; the result as `matrix`'s elements are.
template <typename Element>
std::array<Element, 16> InverseMatrix(const Element* matrix) {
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
  std::array<Element, 16> result = {};
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) result[(row * 4) + column] = static_cast<Element>(rows[row][4 + column]);
  }
  return result;
}

// How far a camera's picture is moved by its jitter: xy render pixels (x right, y down), zw pixels x view depth.
struct FrameJitter {
  std::array<float, 4> whole = {};
  std::array<float, 2> words = {};  // of whole's xy, what the camera's rows do not hold
};

// From what the rows do not hold of it (`words`): the shear the rows have is the rest.
inline FrameJitter FrameJitterOf(std::span<const float, 16> rows, const std::array<float, 4>& words, float width, float height) {
  const auto along_view = [&](size_t row) {
    return ((rows[row * 4] * rows[12]) + (rows[(row * 4) + 1] * rows[13]) + (rows[(row * 4) + 2] * rows[14]))
           / std::max((rows[12] * rows[12]) + (rows[13] * rows[13]) + (rows[14] * rows[14]), 1e-12f);
  };
  return {.whole = {(along_view(0) * 0.5f * width) + words[0], (along_view(1) * -0.5f * height) + words[1], words[2], words[3]},
          .words = {words[0], words[1]}};
}

// This frame's clip space to last frame's and back, for row vectors.
struct ClipMotion {
  std::array<float, 16> to_previous = {};
  std::array<float, 16> from_previous = {};
};

// Both ways from the bridge's view-projections (row vectors: the rows' transposes, frame_generation.hpp SetCamera), each moved
// to `eye`, this frame's place, for both frames [REF: Streamline 2.14.16 sl_consts.h:193-199, sl_matrix_helpers.h:135-170].
// [OURS: the whole view-projection's inverse, in doubles, rounded once at the end. NVIDIA's inverts each camera's rigid view
// and multiplies the projections in; the bridge holds last frame's camera as its view-projection alone.] The absolute rows'
// float32 product was up to 0.3 pixel off at 1 km from the middle, 4K, near plane 1 m, and more with a nearer one.
inline ClipMotion MotionBetweenClips(const float* view_projection, const float* previous_view_projection,
                                     std::span<const float, 3> eye) {
  const auto from_eye = [&](const float* stored) {
    std::array<float, 16> rows = {};
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) rows[(row * 4) + column] = stored[(column * 4) + row];
    }
    std::array<double, 16> moved = frame_history::RowsFromEye(rows, eye);
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = row + 1; column < 4; ++column) std::swap(moved[(row * 4) + column], moved[(column * 4) + row]);
    }
    return moved;
  };
  const auto between = [](const std::array<double, 16>& from, const std::array<double, 16>& to) {
    const std::array<double, 16> clip_to_eye = InverseMatrix(from.data());
    std::array<float, 16> result = {};
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) {
        double sum = 0.;
        for (size_t k = 0; k < 4; ++k) sum += clip_to_eye[(row * 4) + k] * to[(k * 4) + column];
        result[(row * 4) + column] = static_cast<float>(sum);
      }
    }
    return result;
  };
  const std::array<double, 16> now = from_eye(view_projection);
  const std::array<double, 16> before = from_eye(previous_view_projection);
  return {.to_previous = between(now, before), .from_previous = between(before, now)};
}

}  // namespace twattila::dlaa_helper
