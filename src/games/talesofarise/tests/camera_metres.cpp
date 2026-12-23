/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Ray Reconstruction's matrices (dlss_graphics.hpp Evaluate, matrix.hpp InMetres) beside a specular hit distance in metres,
 * on the processor alone: NVIDIA's integration guide 3.4.9, "Row Major Order", one world space for the hit distance and the
 * World To View and View To Clip matrices; the row vectors of NVIDIA's own caller (dx12_forest_ray_tracing upscale_dlss.cpp:
 * glm's column vectors in memory order).
 *  units   A world point in metres through both matrices is the same pixel and depth as the game's point in centimetres, its
 *          clip w the view depth in metres; the inverse view's row 3 is the camera's place in metres (the translation's sign).
 *  mirror  The reflection of a point in the ground, found again from the pixel's depth and its hit distance, is where the
 *          moved camera sees it. CONTROLS: the matrices left in centimetres, and the transposed ones, miss it by pixels.
 * Run by test/tw_tales_unit (its argument, the add-on's source folder, is not read).
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <random>
#include <string>

#include "../../talesofarise_dlss/matrix.hpp"

namespace {

using Matrix = std::array<float, 16>;
using Vector = std::array<double, 4>;

constexpr double METRES = 0.01;  // a centimetre
constexpr double WIDTH = 1920.0;
constexpr double HEIGHT = 1080.0;
constexpr float NEAR_PLANE = 10.f;  // UE's near plane (cm)

Vector Transform(const Vector& vector, const Matrix& matrix) {
  Vector result = {};
  for (size_t column = 0; column < 4; ++column) {
    for (size_t row = 0; row < 4; ++row) result[column] += vector[row] * matrix[(row * 4) + column];
  }
  return result;
}

std::array<double, 2> Pixel(const Vector& clip) {
  return {((clip[0] / clip[3] * 0.5) + 0.5) * WIDTH, (0.5 - (clip[1] / clip[3] * 0.5)) * HEIGHT};
}

double Distance(const std::array<double, 2>& a, const std::array<double, 2>& b) { return std::hypot(a[0] - b[0], a[1] - b[1]); }

struct Camera {
  Matrix world_to_view = {};
  Matrix view_to_clip = {};
};

// UE's camera at `position` (cm, z up), turned by `yaw` and down by `pitch`, as Evaluate makes it from the View: the
// translated world's view, PreViewTranslation (-the position) before it, the depth turned forward (near 0, infinity 1).
Camera MakeCamera(const std::array<float, 3>& position, float yaw, float pitch) {
  const std::array<float, 3> forward = {std::cos(yaw) * std::cos(pitch), std::sin(yaw) * std::cos(pitch), -std::sin(pitch)};
  const std::array<float, 3> right = {-std::sin(yaw), std::cos(yaw), 0.f};
  const std::array<float, 3> up = {std::cos(yaw) * std::sin(pitch), std::sin(yaw) * std::sin(pitch), std::cos(pitch)};
  Camera camera;
  for (size_t row = 0; row < 3; ++row) {
    camera.world_to_view[(row * 4) + 0] = right[row];
    camera.world_to_view[(row * 4) + 1] = up[row];
    camera.world_to_view[(row * 4) + 2] = forward[row];
  }
  camera.world_to_view[15] = 1.f;
  for (size_t column = 0; column < 3; ++column) {
    for (size_t row = 0; row < 3; ++row) camera.world_to_view[12 + column] -= position[row] * camera.world_to_view[(row * 4) + column];
  }
  camera.view_to_clip[0] = 1.2f;
  camera.view_to_clip[5] = 1.2f * static_cast<float>(WIDTH / HEIGHT);
  camera.view_to_clip[10] = 1.f;
  camera.view_to_clip[11] = 1.f;
  camera.view_to_clip[14] = -NEAR_PLANE;
  return camera;
}

Camera InMetres(const Camera& camera) {
  return {.world_to_view = talesofarise::dlss::InMetres(camera.world_to_view), .view_to_clip = talesofarise::dlss::InMetres(camera.view_to_clip)};
}

Matrix Transposed(const Matrix& matrix) {
  Matrix result = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) result[(column * 4) + row] = matrix[(row * 4) + column];
  }
  return result;
}

// Where the last camera sees a pixel's reflection, from what Ray Reconstruction gets: the pixel, its device depth, the hit
// distance and both cameras (a flat mirror's picture lies the hit distance behind its surface, along the view ray).
std::array<double, 2> ReflectionPixel(const std::array<double, 2>& pixel, double depth, double hit_distance, const Camera& camera, const Camera& last) {
  const Vector clip = {(pixel[0] / WIDTH * 2.0) - 1.0, 1.0 - (pixel[1] / HEIGHT * 2.0), depth, 1.0};
  Vector view = Transform(clip, talesofarise::frame_generation::Inverse(camera.view_to_clip));
  for (double& value : view) value /= view[3];
  const double length = std::hypot(view[0], view[1], view[2]);
  for (size_t axis = 0; axis < 3; ++axis) view[axis] *= (length + hit_distance) / length;
  return Pixel(Transform(Transform(Transform(view, talesofarise::frame_generation::Inverse(camera.world_to_view)), last.world_to_view), last.view_to_clip));
}

}  // namespace

int main() {
  int failures = 0;
  const auto expect = [&](bool passed, const std::string& what) {
    std::cout << (passed ? "ok   " : "FAIL ") << what << "\n";
    failures += passed ? 0 : 1;
  };
  const std::array<float, 3> position = {1200.f, -800.f, 170.f};
  const Camera camera = MakeCamera(position, 0.4f, 0.15f);
  const Camera last = MakeCamera({1150.f, -780.f, 175.f}, 0.41f, 0.15f);
  const Camera metres = InMetres(camera);
  const Camera last_metres = InMetres(last);

  const Matrix view_to_world = talesofarise::frame_generation::Inverse(metres.world_to_view);
  double place_error = 0.0;
  for (size_t axis = 0; axis < 3; ++axis) place_error = std::max(place_error, std::abs(view_to_world[12 + axis] - (position[axis] * METRES)));
  expect(place_error < 1e-4, "units: the camera's place in metres (" + std::to_string(place_error) + " m off)");

  std::mt19937 random(1222);
  const auto between = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); };
  double pixel_error = 0.0;
  double depth_error = 0.0;
  double w_error = 0.0;
  double mirror_error = 0.0;
  double centimetre_miss = INFINITY;
  double transposed_miss = INFINITY;
  for (int point = 0; point < 1000; ++point) {
    // A point on the ground (z 0, the mirror) in view: a ray below the horizon through a pixel of the picture's lower half.
    const std::array<double, 2> pixel = {between(200.0, WIDTH - 200.0), between(HEIGHT * 0.55, HEIGHT - 50.0)};
    const Vector view_ray = {((pixel[0] / WIDTH * 2.0) - 1.0) / camera.view_to_clip[0], (1.0 - (pixel[1] / HEIGHT * 2.0)) / camera.view_to_clip[5], 1.0, 0.0};
    const Vector world_ray = Transform(view_ray, talesofarise::frame_generation::Inverse(camera.world_to_view));
    const double steps = -position[2] / world_ray[2];
    const Vector ground = {position[0] + (world_ray[0] * steps), position[1] + (world_ray[1] * steps), 0.0, 1.0};
    const Vector clip = Transform(Transform(ground, camera.world_to_view), camera.view_to_clip);
    const Vector ground_metres = {ground[0] * METRES, ground[1] * METRES, 0.0, 1.0};
    const Vector clip_metres = Transform(Transform(ground_metres, metres.world_to_view), metres.view_to_clip);
    pixel_error = std::max(pixel_error, Distance(Pixel(clip), Pixel(clip_metres)));
    depth_error = std::max(depth_error, std::abs((clip[2] / clip[3]) - (clip_metres[2] / clip_metres[3])));
    w_error = std::max(w_error, std::abs((clip[3] * METRES) - clip_metres[3]));

    // What the ground shows there: the reflected ray's hit 2 to 20 m on; the last camera saw it at its mirror image.
    const double hit_distance = between(2.0, 20.0);
    const double ray_length = std::hypot(world_ray[0], world_ray[1], world_ray[2]);
    Vector image = {0.0, 0.0, 0.0, 1.0};
    for (size_t axis = 0; axis < 3; ++axis) image[axis] = ground[axis] + (world_ray[axis] / ray_length * hit_distance / METRES);
    const auto truth = Pixel(Transform(Transform(image, last.world_to_view), last.view_to_clip));
    const double depth = clip[2] / clip[3];
    mirror_error = std::max(mirror_error, Distance(truth, ReflectionPixel(pixel, depth, hit_distance, metres, last_metres)));
    centimetre_miss = std::min(centimetre_miss, Distance(truth, ReflectionPixel(pixel, depth, hit_distance, camera, last)));
    const Camera transposed = {.world_to_view = Transposed(metres.world_to_view), .view_to_clip = Transposed(metres.view_to_clip)};
    const Camera last_transposed = {.world_to_view = Transposed(last_metres.world_to_view), .view_to_clip = Transposed(last_metres.view_to_clip)};
    const double miss = Distance(truth, ReflectionPixel(pixel, depth, hit_distance, transposed, last_transposed));
    transposed_miss = std::min(transposed_miss, std::isfinite(miss) ? miss : INFINITY);
  }
  expect(pixel_error < 0.01, "units: the same pixel (" + std::to_string(pixel_error) + " px off at most)");
  expect(depth_error < 1e-5, "units: the same device depth (" + std::to_string(depth_error) + " off at most)");
  expect(w_error < 1e-3, "units: clip w the view depth in metres (" + std::to_string(w_error) + " m off at most)");
  expect(mirror_error < 0.05, "mirror: the reflection where the last camera saw it (" + std::to_string(mirror_error) + " px off at most)");
  expect(centimetre_miss > 1.0, "control, mirror: the matrices in centimetres miss it by " + std::to_string(centimetre_miss) + " px at least");
  expect(transposed_miss > 1.0, "control, mirror: the transposed matrices miss it by " + std::to_string(transposed_miss) + " px at least");
  std::cout << (failures == 0 ? "camera_metres: all passed\n" : "camera_metres: FAILED\n");
  return (failures == 0) ? 0 : 1;
}
