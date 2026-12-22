/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The camera frame generation gets: ClipToPreviousClip (dlaa_helper/fg_d3d12.hpp) against the same matrix from the two cameras
// moved to this frame's place, in doubles (Streamline's calcCameraToPrevCamera [NV: sl_matrix_helpers.h:154-170]), for four of
// Attila's battle cameras (tw_rt_places' cameras.hpp), 3840 x 2160, distances 1 m to 8 km.
// Bars (12-22, before any run):
// F1 a camera that stands still: every pixel back on itself within 0.001 pixels, its depth within 1e-7.
// F2 last frame's camera 1.7 m away and 0.6 degrees turned: every pixel within 0.001 pixels of the right one.
// F3 prevClipToClip (its inverse) leads back onto the pixel within 0.001 pixels.
// CONTROL: the matrix as before 12-22 (float32 inverse, float32 sums) has to fail F1 and F2 at every camera 800 m or more away.
#include "src/games/twattila/dlaa_helper/fg_d3d12.hpp"

#include <cstdio>

#include "../tw_rt_places/cameras.hpp"

namespace {

namespace helper = twattila::dlaa_helper;
using Matrix = std::array<double, 16>;  // row vectors: v x M

constexpr double WIDTH = 3840.;
constexpr double HEIGHT = 2160.;

Matrix Product(const Matrix& a, const Matrix& b) {
  Matrix result = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      for (size_t k = 0; k < 4; ++k) result[(row * 4) + column] += a[(row * 4) + k] * b[(k * 4) + column];
    }
  }
  return result;
}

std::array<double, 4> Through(const std::array<double, 4>& v, const Matrix& m) {
  std::array<double, 4> result = {};
  for (size_t column = 0; column < 4; ++column) {
    for (size_t k = 0; k < 4; ++k) result[column] += v[k] * m[(k * 4) + column];
  }
  return {result[0] / result[3], result[1] / result[3], result[2] / result[3], 1.};
}

double Pixels(const std::array<double, 4>& a, const std::array<double, 4>& b) {
  return std::hypot((a[0] - b[0]) * WIDTH / 2., (a[1] - b[1]) * HEIGHT / 2.);
}

// `world_to_clip` for a world moved so that `eye` is its origin.
Matrix FromPlace(const std::array<float, 16>& world_to_clip, const std::array<double, 3>& eye) {
  Matrix result;
  std::ranges::copy(world_to_clip, result.begin());
  for (size_t column = 0; column < 4; ++column) {
    for (size_t axis = 0; axis < 3; ++axis) result[12 + column] += eye[axis] * result[(axis * 4) + column];
  }
  return result;
}

struct Errors {
  double still = 0.;
  double depth = 0.;
  double moving = 0.;
  double back = 0.;
};

template <typename Function>
Errors Judge(const std::array<float, 16>& now, const std::array<float, 16>& before, const std::array<double, 3>& eye, const Function& make) {
  const Matrix still = make(now, now);
  const Matrix moving = make(now, before);
  // The helper stores its inverse in float32 too.
  Matrix back = helper::InverseMatrix(moving.data());
  std::ranges::transform(back, back.begin(), [](double value) { return static_cast<double>(static_cast<float>(value)); });
  const Matrix right = Product(helper::InverseMatrix(FromPlace(now, eye).data()), FromPlace(before, eye));
  // The depth of a distance along the view: clip z / clip w at a place that far before the camera.
  const Matrix from_eye = FromPlace(now, eye);
  const std::array<double, 3> forward = {from_eye[3], from_eye[7], from_eye[11]};
  Errors worst;
  for (int y = 0; y <= 24; ++y) {
    for (int x = 0; x <= 32; ++x) {
      for (double distance = 1.; distance < 8000.; distance *= 1.6) {
        const auto axis = Through({forward[0] * distance, forward[1] * distance, forward[2] * distance, 1.}, from_eye);
        const std::array<double, 4> clip = {(x / 16.) - 1., (y / 12.) - 1., axis[2], 1.};
        const auto itself = Through(clip, still);
        worst.still = std::max(worst.still, Pixels(itself, clip));
        worst.depth = std::max(worst.depth, std::abs(itself[2] - clip[2]));
        const auto wanted = Through(clip, right);
        // Pixels last frame's camera saw (behind it or far outside, a pixel's size means nothing).
        if (std::abs(wanted[0]) > 1.5 || std::abs(wanted[1]) > 1.5 || wanted[2] < 0.) continue;
        const auto got = Through(clip, moving);
        worst.moving = std::max(worst.moving, Pixels(got, wanted));
        worst.back = std::max(worst.back, Pixels(Through(got, back), clip));
      }
    }
  }
  return worst;
}

}  // namespace

int main() {
  uint32_t failed = 0;
  const auto fixed = [](const std::array<float, 16>& now, const std::array<float, 16>& before) {
    Matrix stored = helper::ClipToPreviousClip(now.data(), before.data());
    std::ranges::transform(stored, stored.begin(), [](double value) { return static_cast<double>(static_cast<float>(value)); });
    return stored;
  };
  const auto as_before = [](const std::array<float, 16>& now, const std::array<float, 16>& before) {
    const auto inverse = helper::InverseMatrix(now.data());
    Matrix result;
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) {
        float sum = 0.f;
        for (size_t k = 0; k < 4; ++k) sum += static_cast<float>(inverse[(row * 4) + k]) * before[(k * 4) + column];
        result[(row * 4) + column] = sum;
      }
    }
    return result;
  };
  for (const DumpedCamera& camera : CAMERAS) {
    std::array<float, 120> registers;
    std::memcpy(registers.data(), camera.registers.data(), sizeof(registers));
    const std::array<double, 3> eye = {registers[0], registers[1], registers[2]};
    // c9-c12: the view-projection's rows; row vectors take them turned over.
    std::array<float, 16> now;
    std::array<float, 16> before;
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) now[(row * 4) + column] = registers[36 + (column * 4) + row];
    }
    // Last frame's: the world turned by 0.6 degrees around the vertical through the camera and moved by 1.7 m, then this camera.
    const double angle = 0.6 / 180. * 3.14159265358979;
    const Matrix to_eye = {1., 0., 0., 0., 0., 1., 0., 0., 0., 0., 1., 0., -eye[0] + 1.5, -eye[1] + 0.2, -eye[2] - 0.8, 1.};
    const Matrix turn = {std::cos(angle), 0., std::sin(angle), 0., 0., 1., 0., 0., -std::sin(angle), 0., std::cos(angle), 0., 0., 0., 0., 1.};
    const Matrix last = Product(Product(to_eye, turn), FromPlace(now, eye));
    std::ranges::transform(last, before.begin(), [](double value) { return static_cast<float>(value); });

    const Errors good = Judge(now, before, eye, fixed);
    const Errors old = Judge(now, before, eye, as_before);
    const bool passed = good.still <= 0.001 && good.depth <= 1e-7 && good.moving <= 0.001 && good.back <= 0.001;
    const bool far_away = std::hypot(eye[0], eye[1], eye[2]) >= 800.;
    const bool caught = !far_away || (old.still > 0.001 && old.moving > 0.001);
    std::printf("%s %s: still %.5f px, depth %.1e; moving %.5f px, back %.5f px. CONTROL %s: still %.4f px, depth %.1e; moving %.4f px, back %.4f px\n",
                passed ? "PASS" : "FAIL", camera.name, good.still, good.depth, good.moving, good.back,
                caught ? (far_away ? "fails as it must" : "not judged") : "WRONG (passes)", old.still, old.depth, old.moving, old.back);
    failed += (passed ? 0 : 1) + (caught ? 0 : 1);
  }
  std::printf("%s: %u failed\n", (failed == 0) ? "ALL OK" : "NOT OK", failed);
  return (failed == 0) ? 0 : 1;
}
