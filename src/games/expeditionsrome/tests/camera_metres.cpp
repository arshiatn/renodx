/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The rays' camera (view_matrix.hpp ViewProjectionInMetres) from cameras as Unreal 4.23 makes them: WorldToClip in centimetres,
 * row vectors, depth reversed without a far plane. On the processor. Bars, set before the first run:
 * 1. the forward row's length (row 3, xyz) is 1 within 0.5 %: NRD's own condition here (dlaa_helper/nrd_d3d12.hpp RigidView);
 * 2. a point's clip w is its view depth in metres within 0.01 %;
 * 3. the same point lands on the game's pixel within 0.01 px, and the inverse takes that pixel and depth back to it within 1 mm
 *    + 0.01 % of its distance.
 * Planted fault: the matrix before (columns 0 to 2 x 100, w in centimetres) must miss 1 and 2.
 * Built and run by test/tw_expeditions_unit/run.ps1; -Tests camera_metres.
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <random>

#include "../../talesofarise_dlss/matrix.hpp"
#include "../view_matrix.hpp"

namespace {

using Row = std::array<double, 3>;
constexpr double WIDTH = 3840.0;
constexpr double HEIGHT = 2160.0;

double Dot(const Row& a, const Row& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }

struct Worst {
  double length = 0.0;    // of the forward row, off 1
  double depth = 0.0;     // clip w against the view depth in metres, a share
  double pixel = 0.0;
  double position = 0.0;  // the way back, a share of its allowance
};

// `before`: the matrix with w in centimetres.
Worst Measure(bool before) {
  std::mt19937 random(12u);
  std::uniform_real_distribution<double> unit(-1.0, 1.0);
  Worst worst;
  for (int camera = 0; camera < 200; ++camera) {
    const double yaw = 3.14159265 * unit(random);
    const double pitch = 1.4 * unit(random);
    const Row origin = {2000.0 * unit(random), 2000.0 * unit(random), 300.0 * unit(random)};  // centimetres (farther out the game's own floats round by more than the bars)
    const Row forward = {std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch)};
    const Row right = {-std::sin(yaw), std::cos(yaw), 0.0};
    const Row up = {-std::sin(pitch) * std::cos(yaw), -std::sin(pitch) * std::sin(yaw), std::cos(pitch)};
    const double zoom = 1.0 + (0.8 * unit(random));
    const double near_plane = 10.0;
    // World to clip, row vectors: x, y the scaled view axes, z the near plane alone, w the view depth.
    std::array<std::array<float, 4>, 4> world_to_clip = {};
    for (size_t axis = 0; axis < 3; ++axis) {
      world_to_clip[axis] = {static_cast<float>(right[axis] * zoom), static_cast<float>(up[axis] * zoom * WIDTH / HEIGHT), 0.f,
                             static_cast<float>(forward[axis])};
    }
    world_to_clip[3] = {static_cast<float>(-Dot(origin, right) * zoom), static_cast<float>(-Dot(origin, up) * zoom * WIDTH / HEIGHT),
                        static_cast<float>(near_plane), static_cast<float>(-Dot(origin, forward))};
    auto matrix = expeditionsrome::dlss::ViewProjectionInMetres(world_to_clip);
    if (before) {
      for (float& value : matrix) value *= 100.f;
    }
    const auto inverse = talesofarise::frame_generation::Inverse(matrix);
    worst.length = std::max(worst.length, std::abs(std::sqrt(Dot({matrix[12], matrix[13], matrix[14]}, {matrix[12], matrix[13], matrix[14]})) - 1.0));
    for (int point = 0; point < 50; ++point) {
      const double depth = 100.0 * std::exp2(8.0 * std::abs(unit(random)));  // 1 to 256 m
      const double across = depth * unit(random) / zoom;
      const double along = depth * unit(random) * HEIGHT / WIDTH / zoom;
      std::array<double, 4> metres = {0.0, 0.0, 0.0, 1.0};
      for (size_t axis = 0; axis < 3; ++axis) {
        metres[axis] = (origin[axis] + (forward[axis] * depth) + (right[axis] * across) + (up[axis] * along)) / 100.0;
      }
      std::array<double, 4> clip = {};
      for (size_t row = 0; row < 4; ++row) {
        for (size_t column = 0; column < 4; ++column) clip[row] += matrix[(row * 4) + column] * metres[column];
      }
      worst.depth = std::max(worst.depth, std::abs((clip[3] / (depth / 100.0)) - 1.0));
      // The game's own pixel, from its view axes.
      const double game_x = across * zoom / depth;
      const double game_y = along * zoom * WIDTH / HEIGHT / depth;
      worst.pixel = std::max({worst.pixel, std::abs((clip[0] / clip[3]) - game_x) * WIDTH / 2.0, std::abs((clip[1] / clip[3]) - game_y) * HEIGHT / 2.0});
      const std::array<double, 4> screen = {game_x, game_y, near_plane / depth, 1.0};
      std::array<double, 4> back = {};
      for (size_t row = 0; row < 4; ++row) {
        for (size_t column = 0; column < 4; ++column) back[row] += inverse[(row * 4) + column] * screen[column];
      }
      const Row off = {(back[0] / back[3]) - metres[0], (back[1] / back[3]) - metres[1], (back[2] / back[3]) - metres[2]};
      worst.position = std::max(worst.position, std::sqrt(Dot(off, off)) / (0.001 + (0.0001 * depth / 100.0)));
    }
  }
  return worst;
}

}  // namespace

int main() {
  const Worst now = Measure(false);
  const Worst before = Measure(true);
  std::printf("now: forward row off 1 by %.2g, depth by %.2g, %.2g px, the way back %.2g of its allowance\n", now.length, now.depth, now.pixel, now.position);
  std::printf("planted fault (w in centimetres): forward row off 1 by %.3g, depth by %.3g\n", before.length, before.depth);
  const bool good = now.length <= 0.005 && now.depth <= 1e-4 && now.pixel <= 0.01 && now.position <= 1.0;
  const bool caught = before.length > 0.005 && before.depth > 1e-4;
  std::printf(good && caught ? "PASS camera_metres\n" : "FAIL camera_metres\n");
  return (good && caught) ? 0 : 1;
}
