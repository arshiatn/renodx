/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * tests.cpp's numbers: half floats, row-vector matrices (AMD's convention: v' = vM, rows contiguous, ffx_denoiser.h
 * `view`), a made-up scene seen by two cameras, and the camera arrays the host sends, in double.
 */

#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tw_rrg {

using Float4 = std::array<float, 4>;
using Half4 = std::array<uint16_t, 4>;
using Vec3 = std::array<double, 3>;
using Matrix = std::array<std::array<double, 4>, 4>;
using Registers = std::array<Float4, 4>;  // clip = dot(position, row)

inline float FromHalf(uint16_t half) {
  const uint32_t exponent = (half >> 10) & 31u;
  const uint32_t mantissa = half & 1023u;
  const float sign = ((half & 0x8000u) != 0) ? -1.f : 1.f;
  if (exponent == 31u) return (mantissa != 0) ? std::numeric_limits<float>::quiet_NaN() : (sign * std::numeric_limits<float>::infinity());
  if (exponent == 0u) return sign * std::ldexp(static_cast<float>(mantissa), -24);
  return sign * std::ldexp(static_cast<float>(mantissa | 1024u), static_cast<int>(exponent) - 25);
}

// The distance between two half floats of this size.
inline double HalfStep(double value) { return std::ldexp(1.0, std::max(static_cast<int>(std::floor(std::log2(std::max(std::abs(value), 1e-30)))) - 10, -24)); }

inline Vec3 operator+(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
inline Vec3 operator-(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline Vec3 operator*(const Vec3& a, double s) { return {a[0] * s, a[1] * s, a[2] * s}; }
inline double Dot(const Vec3& a, const Vec3& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
inline Vec3 Cross(const Vec3& a, const Vec3& b) { return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])}; }
inline double Length(const Vec3& a) { return std::sqrt(Dot(a, a)); }
inline Vec3 Unit(const Vec3& a) { return a * (1.0 / Length(a)); }

inline Matrix Multiply(const Matrix& a, const Matrix& b) {
  Matrix out = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      for (size_t k = 0; k < 4; ++k) out[row][column] += a[row][k] * b[k][column];
    }
  }
  return out;
}

inline Matrix Inverse(Matrix m) {
  Matrix out = {};
  for (size_t i = 0; i < 4; ++i) out[i][i] = 1.0;
  for (size_t column = 0; column < 4; ++column) {
    size_t pivot = column;
    for (size_t row = column + 1; row < 4; ++row) {
      if (std::abs(m[row][column]) > std::abs(m[pivot][column])) pivot = row;
    }
    std::swap(m[column], m[pivot]);
    std::swap(out[column], out[pivot]);
    const double scale = 1.0 / m[column][column];
    for (size_t k = 0; k < 4; ++k) {
      m[column][k] *= scale;
      out[column][k] *= scale;
    }
    for (size_t row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double factor = m[row][column];
      for (size_t k = 0; k < 4; ++k) {
        m[row][k] -= factor * m[column][k];
        out[row][k] -= factor * out[column][k];
      }
    }
  }
  return out;
}

// AMD's Transformation.hlsli NdcSpaceToWorldSpace / NdcSpaceToViewSpace: a clip point through an inverse matrix, over its w.
inline Vec3 NdcSpaceTo(const Vec3& ndc, const Matrix& from_clip) {
  std::array<double, 4> out = {};
  for (size_t column = 0; column < 4; ++column) out[column] = (ndc[0] * from_clip[0][column]) + (ndc[1] * from_clip[1][column]) + (ndc[2] * from_clip[2][column]) + from_clip[3][column];
  return {out[0] / out[3], out[1] / out[3], out[2] / out[3]};
}

struct SentCamera {
  Matrix view = {};
  Matrix projection = {};
};

// What the host sends (brief section 2: Nrd12::Run's two arrays, nrd_d3d12.hpp, then view[12..14] and projection[14] x
// metres_per_unit), rounded to the floats of FfxApiMatrix4x4.
inline SentCamera CameraOf(const Registers& rows, double view_metres, double projection_metres) {
  const auto axis = [&](size_t index) { return Vec3{rows[index][0], rows[index][1], rows[index][2]}; };
  const Vec3 forward = axis(3);
  std::array<Vec3, 2> directions;
  std::array<double, 2> scales = {};
  std::array<double, 2> moves = {};
  for (size_t index = 0; index < 2; ++index) {
    const double shear = Dot(axis(index), forward);
    const Vec3 along = axis(index) - forward * shear;
    scales[index] = Length(along);
    directions[index] = along * (1.0 / scales[index]);
    moves[index] = (rows[index][3] - shear * rows[3][3]) / scales[index];
  }
  const double depth_scale = Dot(axis(2), forward);
  SentCamera camera;
  for (size_t k = 0; k < 3; ++k) camera.view[k] = {directions[0][k], directions[1][k], forward[k], 0.0};
  camera.view[3] = {moves[0] * view_metres, moves[1] * view_metres, rows[3][3] * view_metres, 1.0};
  camera.projection[0][0] = scales[0];
  camera.projection[1][1] = scales[1];
  camera.projection[2] = {0.0, 0.0, depth_scale, 1.0};
  camera.projection[3][2] = (rows[2][3] - depth_scale * rows[3][3]) * projection_metres;
  for (Matrix* matrix : {&camera.view, &camera.projection}) {
    for (auto& row : *matrix) {
      for (double& value : row) value = static_cast<float>(value);
    }
  }
  return camera;
}

inline std::array<double, 4> Clip(const Registers& rows, const Float4& position) {
  std::array<double, 4> clip = {};
  for (size_t row = 0; row < 4; ++row) {
    clip[row] = (static_cast<double>(rows[row][0]) * position[0]) + (static_cast<double>(rows[row][1]) * position[1]) + (static_cast<double>(rows[row][2]) * position[2]) + rows[row][3];
  }
  return clip;
}

struct Eye {
  Vec3 place = {5.0, 10.0, -3.0};
  double yaw = 0.3;
  double pitch = -0.19;
};

// A frame as the helper has it: world units, the two cameras, the pixels' positions.
struct View {
  std::string name;
  uint32_t width = 0;
  uint32_t height = 0;
  double metres = 1.0;                  // a world unit
  std::array<double, 2> jitter = {};    // the drawn picture's shift, pixels, x right, y down (jitter_x, jitter_y)
  Registers now = {};
  Registers before = {};
  Float4 camera = {};
  std::vector<Float4> positions;
  std::vector<Float4> normals;       // the surface's own, facing the camera (made-up scenes only)
  std::vector<float> depth_before;   // last frame's view z, metres, 0 the sky
  std::vector<Float4> motion;        // the game's: render pixels to where the pixel was, and its depth then less its depth now, world units (a recording: 0); empty: none
  std::vector<uint8_t> moving;       // empty: nothing
  std::vector<uint8_t> moving_before;  // the same of last frame's picture: what it hid is new now
};

// A tilted ground, three balls (the last one moves 0.6 m a frame) and the sky, in metres.
inline std::optional<std::pair<Vec3, Vec3>> CastRay(const Vec3& origin, const Vec3& direction, bool last_frame, bool* on_moving_ball) {
  double nearest = 9000.0;
  std::optional<std::pair<Vec3, Vec3>> hit;
  const Vec3 up = Unit({-0.08, 1.0, 0.03});
  if (Dot(up, direction) < -1e-9) {
    const double t = -Dot(up, origin) / Dot(up, direction);
    if (t > 0.0 && t < nearest) {
      nearest = t;
      hit = {origin + direction * t, up};
      *on_moving_ball = false;
    }
  }
  const std::array<std::pair<Vec3, double>, 3> balls = {{{{12.0, 4.0, 22.0}, 4.0}, {{40.0, 9.0, 60.0}, 11.0}, {{last_frame ? 3.4 : 4.0, 5.0, 14.0}, 2.5}}};
  for (size_t index = 0; index < balls.size(); ++index) {
    const Vec3 to = origin - balls[index].first;
    const double b = Dot(to, direction);
    const double inside = (b * b) - (Dot(to, to) - balls[index].second * balls[index].second);
    if (inside <= 0.0) continue;
    const double t = -b - std::sqrt(inside);
    if (t <= 0.0 || t >= nearest) continue;
    nearest = t;
    const Vec3 point = origin + direction * t;
    hit = {point, Unit(point - balls[index].first)};
    *on_moving_ball = index == 2;
  }
  return hit;
}

inline View MakeView(const std::string& name, uint32_t width, uint32_t height, const Eye& now, const Eye& before, const std::array<double, 2>& jitter, double metres = 1.0) {
  View view = {.name = name, .width = width, .height = height, .metres = metres, .jitter = jitter};
  // Attila's own (recordings: 1.0000, 13004, 65.0 degrees).
  constexpr double NEAR_PLANE = 1.0;
  constexpr double FAR_PLANE = 13004.0;
  const double tan_y = std::tan(32.5 * 3.14159265358979 / 180.0);
  const double tan_x = tan_y * width / height;
  struct Axes {
    Vec3 right;
    Vec3 up;
    Vec3 forward;
  };
  const auto axes_of = [](const Eye& eye) {
    const Vec3 forward = {std::cos(eye.pitch) * std::sin(eye.yaw), std::sin(eye.pitch), std::cos(eye.pitch) * std::cos(eye.yaw)};
    const Vec3 right = Unit(Cross({0.0, 1.0, 0.0}, forward));
    return Axes{right, Cross(forward, right), forward};
  };
  const auto registers_of = [&](const Eye& eye) {
    const Axes axes = axes_of(eye);
    Registers rows = {};
    const auto set = [&](size_t row, const Vec3& axis, double scale, double bias) {
      for (size_t k = 0; k < 3; ++k) rows[row][k] = static_cast<float>(axis[k] * scale);
      rows[row][3] = static_cast<float>(((-Dot(axis, eye.place) * scale) + bias) / metres);
    };
    const double depth_scale = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
    set(0, axes.right, 1.0 / tan_x, 0.0);
    set(1, axes.up, 1.0 / tan_y, 0.0);
    set(2, axes.forward, depth_scale, -NEAR_PLANE * depth_scale);
    set(3, axes.forward, 1.0, 0.0);
    return rows;
  };
  view.now = registers_of(now);
  view.before = registers_of(before);
  for (size_t k = 0; k < 3; ++k) view.camera[k] = static_cast<float>(now.place[k] / metres);
  const size_t count = static_cast<size_t>(width) * height;
  view.positions.assign(count, {});
  view.normals.assign(count, {});
  view.depth_before.assign(count, 0.f);
  view.motion.assign(count, {});
  view.moving.assign(count, 0);
  view.moving_before.assign(count, 0);
  const Axes now_axes = axes_of(now);
  const Axes before_axes = axes_of(before);
  const auto ray = [&](const Axes& axes, double ndc_x, double ndc_y) { return Unit(axes.forward + axes.right * (ndc_x * tan_x) + axes.up * (ndc_y * tan_y)); };
  const auto pixel_of = [&](const Eye& eye, const Axes& axes, const Vec3& point) {
    const Vec3 to = point - eye.place;
    const double z = Dot(to, axes.forward);
    return std::array<double, 2>{(Dot(to, axes.right) / (z * tan_x) + 1.0) * 0.5 * width, (1.0 - Dot(to, axes.up) / (z * tan_y)) * 0.5 * height};
  };
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < width; ++x) {
      const size_t index = (static_cast<size_t>(y) * width) + x;
      // The picture is drawn shifted by the jitter: a pixel's middle shows what an unshifted camera sees that much to the side.
      const double ndc_x = ((x + 0.5 - jitter[0]) / width * 2.0) - 1.0;
      const double ndc_y = 1.0 - ((y + 0.5 - jitter[1]) / height * 2.0);
      bool ball = false;
      if (const auto hit = CastRay(now.place, ray(now_axes, ndc_x, ndc_y), false, &ball)) {
        const Vec3 point = hit->first;
        for (size_t k = 0; k < 3; ++k) {
          view.positions[index][k] = static_cast<float>(point[k] / metres);
          view.normals[index][k] = static_cast<float>(hit->second[k]);
        }
        view.positions[index][3] = static_cast<float>(Length(point - now.place) / metres);
        view.moving[index] = ball ? 1 : 0;
        const Vec3 was = ball ? (point - Vec3{0.6, 0.0, 0.0}) : point;
        const std::array<double, 2> here = pixel_of(now, now_axes, point);
        const std::array<double, 2> there = pixel_of(before, before_axes, was);
        const double nearer = Dot(was - before.place, before_axes.forward) - Dot(point - now.place, now_axes.forward);
        view.motion[index] = {static_cast<float>(there[0] - here[0]), static_cast<float>(there[1] - here[1]), static_cast<float>(nearer / metres)};
      }
      const double last_x = ((x + 0.5) / width * 2.0) - 1.0;
      const double last_y = 1.0 - ((y + 0.5) / height * 2.0);
      if (const auto hit = CastRay(before.place, ray(before_axes, last_x, last_y), true, &ball)) {
        view.depth_before[index] = static_cast<float>(Dot(hit->first - before.place, before_axes.forward));
        view.moving_before[index] = ball ? 1 : 0;
      }
    }
  }
  return view;
}

}  // namespace tw_rrg
