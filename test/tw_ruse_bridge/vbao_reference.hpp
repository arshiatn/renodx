/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// R.U.S.E.'s ground GT-VBAO (src/games/ruse/ground_vbao.cs_5_0.hlsl with twattila/bitmask.hlsli) written out in plain C++
// in double precision, a pixel at a time: what tests.cpp's part 6 holds the graphics card's occlusion against. Written
// from the formulas, not from the compiled shader: the two rotations are Rodrigues' (the shader's are quaternions with
// z 0). The one part kept in float is the per-pixel noise: a product near 4,000 whose fraction alone counts, so its float
// rounding is part of the pattern the shader defines.

#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

namespace vbao_reference {

using Vector = std::array<double, 3>;

inline Vector operator+(const Vector& a, const Vector& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
inline Vector operator-(const Vector& a, const Vector& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline Vector operator*(const Vector& a, double scale) { return {a[0] * scale, a[1] * scale, a[2] * scale}; }
inline double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
inline Vector Cross(const Vector& a, const Vector& b) {
  return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])};
}
inline double Length(const Vector& a) { return std::sqrt(Dot(a, a)); }
inline Vector Unit(const Vector& a) { return a * (1. / Length(a)); }
inline double Fraction(double value) { return value - std::floor(value); }
inline double Saturate(double value) { return std::clamp(value, 0., 1.); }

constexpr double PI = 3.14159265358979323846;
constexpr int SECTORS = 32;
constexpr int SLICES = 4;
constexpr double GOLDEN = 0.618034;

// `v` turned by the shortest rotation that takes the unit vector `from` onto the unit vector `to`.
inline Vector Turn(const Vector& v, const Vector& from, const Vector& to) {
  const Vector axis = Cross(from, to);
  const Vector across = Cross(axis, v);
  return v + across + (Cross(axis, across) * (1. / (1. + Dot(from, to))));
}

// The polynomial acos the bitmask is defined with.
inline double Acos(double x) {
  const double magnitude = std::min(std::abs(x), 1.);
  const double angle = ((0.5 * PI) + ((-0.20491203 + (0.04832927 * magnitude)) * magnitude)) * std::sqrt(1. - magnitude);
  return (x >= 0.) ? angle : (PI - angle);
}

// The cosine-weighted share of a slice up to `x` (0-1 across the hemisphere around its projected normal).
inline double CosineShare(double x, double normal_angle, double cos_normal, bool positive) {
  if (x <= 0. || x >= 1.) return x;
  const double phi = (x * PI) - (0.5 * PI);
  const double angle = -normal_angle;
  const double sine = std::sin(angle);
  const double share = positive ? ((3. * cos_normal) - std::cos(angle - (2. * phi)) + (((4. * angle) - (2. * phi) + PI) * sine))
                                : (cos_normal + std::cos(angle - (2. * phi)) + (((2. * phi) + PI) * sine));
  return share / (4. * (cos_normal + (angle * sine)));
}

struct Frame {
  const float* depth = nullptr;  // width x height, tight rows
  int width = 0;
  int height = 0;
  std::array<float, 32> settings = {};  // the shader's cbuffer: projection, size, range, to_previous, options

  [[nodiscard]] double Depth(int x, int y) const {
    return depth[(static_cast<size_t>(std::clamp(y, 0, height - 1)) * width) + std::clamp(x, 0, width - 1)];
  }

  // The view-space point (x right, y up, z forward) at a place on screen in pixels.
  [[nodiscard]] Vector Point(double x, double y, double pixel_depth) const {
    const double z = settings[3] / std::min(pixel_depth - settings[2], -1e-9);
    return {((2. * x / width) - 1.) * z / settings[0], (1. - (2. * y / height)) * z / settings[1], z};
  }

  // Nothing where nothing was drawn.
  [[nodiscard]] std::optional<Vector> PixelPoint(int x, int y) const {
    const double pixel_depth = Depth(x, y);
    if (pixel_depth >= 1.) return std::nullopt;
    return Point(x + 0.5, y + 0.5, pixel_depth);
  }
};

// Three noise values (0-1): the pixel's place on a 64 x 64 Hilbert curve, 288 on a frame, through the R3 sequence.
inline std::array<float, 3> Noise(uint32_t x, uint32_t y, uint32_t frame) {
  x &= 63u;
  y &= 63u;
  uint32_t index = 0u;
  for (uint32_t level = 32u; level > 0u; level >>= 1u) {
    const bool right = (x & level) != 0u;
    const bool up = (y & level) != 0u;
    index += level * level * ((right ? 3u : 0u) ^ (up ? 1u : 0u));
    if (up) continue;
    if (right) {
      x = 63u - x;
      y = 63u - y;
    }
    std::swap(x, y);
  }
  index += 288u * (frame % 64u);
  std::array<float, 3> noise = {0.8191725134f, 0.6710436067f, 0.5497004779f};
  for (float& value : noise) {
    const float place = 0.5f + (static_cast<float>(index) * value);
    value = place - std::floor(place);
  }
  return noise;
}

// The slice's direction around the view vector drawn from `u` (0-1) in proportion to the projected normal (`x`, `y`: the
// normal across the view vector).
inline std::array<double, 2> SliceDirection(double x, double y, double u) {
  std::array<double, 2> direction = {std::cos(u * PI), std::sin(u * PI)};
  const double length = std::hypot(x, y);
  if (length == 0.) return direction;
  if ((direction[0] * x) + (direction[1] * y) < 0.) direction = {-direction[0], -direction[1]};
  const double nx = x / length;
  const double ny = y / length;
  const double s = length + ((length - (length * length)) * 0.15);
  constexpr double K = 0.21545;
  const double stretch = 0.5 - (0.5 * s);
  const double across = ((direction[0] * ny) - (direction[1] * nx))
                        * ((0.5 + (0.5 / K)) - std::sqrt(((0.5 - (0.5 / K)) * (0.5 - (0.5 / K))) + ((4. / K) * stretch * stretch)));
  const double magnitude = std::abs(across);
  const double angle = std::abs(((across > 0.) ? 2. : 0.) - std::sqrt(Saturate((((magnitude * K) - K - 1.) * magnitude) + 1.)));
  const double along = (1. - angle) / s;
  const double side = std::sqrt(Saturate(1. - (along * along)));
  return {(side * nx) - (along * ny), (along * nx) + (side * ny)};
}

// The occlusion the shader writes at a pixel: 1 open, 0 closed.
inline double Occlusion(const Frame& frame, int x, int y) {
  const double radius = frame.settings[8];
  const double thickness = frame.settings[9];
  const std::optional<Vector> start = frame.PixelPoint(x, y);
  if (!start) return 1.;
  const Vector position = *start;
  const double radius_x = 0.5 * radius * frame.settings[0] / position[2] * frame.width;
  const double radius_y = 0.5 * radius * frame.settings[1] / position[2] * frame.height;
  const double radius_least = std::min(radius_x, radius_y);
  if (radius_least < 1.) return 1.;

  // The normal: on each axis the neighbour nearer in depth.
  const auto tangent = [&](int step_x, int step_y) {
    const std::optional<Vector> after = frame.PixelPoint(x + step_x, y + step_y);
    const std::optional<Vector> before = frame.PixelPoint(x - step_x, y - step_y);
    if (after && (!before || std::abs((*after)[2] - position[2]) < std::abs(position[2] - (*before)[2]))) return *after - position;
    return position - before.value_or(Vector{});
  };
  const Vector view = Unit(position * -1.);
  Vector normal = Unit(Cross(tangent(1, 0), tangent(0, 1)));
  if (Dot(normal, view) < 0.) normal = normal * -1.;

  const std::array<float, 3> noise = Noise(static_cast<uint32_t>(x), static_cast<uint32_t>(y), static_cast<uint32_t>(frame.settings[10]));
  const int steps = std::min(12, std::max(4, static_cast<int>(radius_least)));
  const Vector pole = {0., 0., (view[2] <= 0.) ? -1. : 1.};
  const Vector normal_in_view = Turn(normal, view, pole);
  double open = 0.;
  for (int slice = 0; slice < SLICES; ++slice) {
    const std::array<double, 2> flat = SliceDirection(normal_in_view[0], normal_in_view[1], (slice + double{noise[0]}) / SLICES);
    const Vector direction = Turn({flat[0], flat[1], 0.}, pole, view);
    const Vector axis = Cross(view, direction);
    const Vector projected = normal - (axis * Dot(normal, axis));
    const double cos_normal = std::clamp(Dot(projected, view) / std::max(Length(projected), 1e-5), -1., 1.);
    const double normal_angle = ((Dot(direction, projected) < 0.) ? -1. : 1.) * Acos(cos_normal);
    const double screen_x = direction[0] - (position[0] * direction[2] / position[2]);
    const double screen_y = -(direction[1] - (position[1] * direction[2] / position[2]));
    const double screen_length = std::hypot(screen_x, screen_y);
    const double jitter = Fraction(double{noise[2]} + (GOLDEN * slice));
    uint32_t covered = 0u;
    for (int step = 0; step < steps; ++step) {
      double distance = (step + Fraction(double{noise[1]} + (GOLDEN * (step + (slice * steps))))) / steps;
      distance = std::max(distance * distance, 1. / radius_least);
      for (const int side : {-1, 1}) {
        const double sample_x = x + 0.5 + (side * screen_x / screen_length * radius_x * distance);
        const double sample_y = y + 0.5 + (side * screen_y / screen_length * radius_y * distance);
        if (sample_x < 0. || sample_y < 0. || sample_x >= frame.width || sample_y >= frame.height) continue;
        std::optional<Vector> sample = frame.PixelPoint(static_cast<int>(sample_x), static_cast<int>(sample_y));
        if (frame.settings[29] != 0.f) {
          // Exact Depth Samples: the depth between the four texels around the sample where they lie on one plane.
          const double left = std::floor(sample_x - 0.5);
          const double top = std::floor(sample_y - 0.5);
          const double blend_x = sample_x - 0.5 - left;
          const double blend_y = sample_y - 0.5 - top;
          const int column = static_cast<int>(left);
          const int row = static_cast<int>(top);
          const std::array<double, 4> depths = {frame.Depth(column, row), frame.Depth(column + 1, row), frame.Depth(column, row + 1),
                                                frame.Depth(column + 1, row + 1)};
          const auto [low, high] = std::ranges::minmax(depths);
          const double between = std::lerp(std::lerp(depths[0], depths[1], blend_x), std::lerp(depths[2], depths[3], blend_x), blend_y);
          if (std::abs(depths[0] + depths[3] - depths[1] - depths[2]) <= (0.05 * (high - low)) + 1e-7 && between < 1.) {
            sample = frame.Point(sample_x, sample_y, between);
          }
        }
        if (!sample) continue;
        const Vector delta = *sample - position;
        const double length = Length(delta);
        if (length <= 1.0000263e-4 || length > radius) continue;
        // The sectors between the sample's front and its back, `thickness` along its own camera ray.
        const Vector back = Unit(delta + (Unit(*sample) * thickness));
        std::array<double, 2> places = {Acos(Dot(delta, view) / length), Acos(Dot(back, view))};
        for (double& place : places) place = Saturate(((side * place) - normal_angle + (0.5 * PI)) / PI);
        std::ranges::sort(places);
        for (double& place : places) {
          place = std::floor(Saturate(CosineShare(place, normal_angle, cos_normal, side > 0) + (jitter / SECTORS)) * SECTORS);
        }
        for (int sector = static_cast<int>(places[0]); sector < static_cast<int>(places[1]); ++sector) covered |= 1u << sector;
      }
    }
    open += 1. - (static_cast<double>(std::popcount(covered)) / SECTORS);
  }
  return Saturate(open / SLICES);
}

}  // namespace vbao_reference
