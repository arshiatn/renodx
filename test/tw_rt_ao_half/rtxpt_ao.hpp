/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The CPU reference of RTXPT 1.9.0's half-resolution AO filters (R-1994 T-1), in double precision, written from RTXPT's
 * text and never from the helper's shader: each rule names its lines there.
 *   SP = Rtxpt/Shaders/IntroSample/AOSpatialPass.hlsl, UP = AOTemporalUpscale.hlsl, CO = IntroSampleCommon.hlsli,
 *   RE = Rtxpt/IntroSample/AORenderer.cpp.
 * Depth is RTXPT's: d = near / view z, 0 the sky (UP:96, :46). Motion is RTXPT's: pixels to the last place in xy, the
 * last view z less this one in z (UP:91-99); its z holds the object's own motion there, the caller's is the static world's.
 */

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <thread>
#include <vector>

namespace rtxpt_ao {

constexpr double NEAR_Z = 0.5;
constexpr double TEMPORAL_ALPHA = 0.9f;  // RE:45, a float

struct Size {
  int width = 0;
  int height = 0;
  bool operator==(const Size&) const = default;
};

// RE:186-191.
inline Size HalfOf(const Size& full) { return {.width = (full.width + 1) / 2, .height = (full.height + 1) / 2}; }

// CO:124-134: the full pixel a half texel stands for.
inline std::array<int, 2> FullOfHalf(int x, int y, const Size& full) {
  return {std::min((x * 2) + (y & 1), full.width - 1), std::min((y * 2) + (x & 1), full.height - 1)};
}

struct Motion {
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
};

// An R8_UNORM image and, per texel, its value before rounding in 8-bit steps: the least and the most where the last
// place is only known within Input::place_error (one value where it is exact); least > most: a texel no run wrote.
struct Image {
  std::vector<uint8_t> texels;
  std::vector<double> least;
  std::vector<double> most;
};

struct Input {
  Size size;
  std::vector<double> depth;   // full resolution
  std::vector<uint8_t> raw;    // half resolution
  std::vector<Motion> motion;  // full resolution
  bool history = false;        // false: none this frame (the first one, and wherever the caller's rule keeps none)
  double place_error = 0.0;    // pixels
};

struct State {
  std::array<std::vector<uint8_t>, 2> history;  // half resolution; RE:366-367, :459 swapped each run
  std::vector<double> last_depth;               // the last frame's depth at the pixels the half texels stand for
  uint32_t read = 0;
};

inline uint8_t Unorm8(double steps) { return static_cast<uint8_t>(std::clamp(std::floor(steps + 0.5), 0.0, 255.0)); }

// RTXPT reads a half texel's depth at the full pixel it stands for (SP:38-39, :70-71; UP:73-75, :133-135).
inline std::vector<double> DepthOfHalf(const Input& input) {
  const Size half = HalfOf(input.size);
  std::vector<double> depth;
  depth.reserve(static_cast<size_t>(half.width) * half.height);
  for (int y = 0; y < half.height; ++y) {
    for (int x = 0; x < half.width; ++x) {
      const auto [full_x, full_y] = FullOfHalf(x, y, input.size);
      depth.push_back(input.depth[(static_cast<size_t>(full_y) * input.size.width) + full_x]);
    }
  }
  return depth;
}

// SP:54, :74-75 and UP:59, :77-83: a tap counts if it is no sky and its depth lies within 5% of the centre's. `margin`:
// the nearest any depth test came to its threshold, relative (a scene must stay far from float32's rounding).
inline bool SameSurface(double tap, double centre, double* margin) {
  if (tap <= 0.0) return false;
  const double difference = std::abs(tap - centre) / centre;
  *margin = std::min(*margin, std::abs(difference - 0.05));
  return difference < 0.05;
}

// `row(y, margin)` over [0, count) on a few threads.
template <typename Row>
void ForRows(int count, double* margin, const Row& row) {
  constexpr int THREADS = 6;
  std::array<double, THREADS> margins;
  margins.fill(*margin);
  std::vector<std::thread> threads;
  for (int thread = 0; thread < THREADS; ++thread) {
    threads.emplace_back([&, thread] {
      double least = margins[thread];
      for (int y = thread; y < count; y += THREADS) row(y, &least);
      margins[thread] = least;
    });
  }
  for (std::thread& thread : threads) thread.join();
  *margin = *std::ranges::min_element(margins);
}

// SP:36-81, the raw image filtered.
inline Image Spatial(const Input& input, double* margin) {
  const Size half = HalfOf(input.size);
  const std::vector<double> depth = DepthOfHalf(input);
  Image out = {.texels = std::vector<uint8_t>(depth.size()), .least = std::vector<double>(depth.size())};
  ForRows(half.height, margin, [&](int y, double* row_margin) {
    for (int x = 0; x < half.width; ++x) {
      const size_t texel = (static_cast<size_t>(y) * half.width) + x;
      double steps = 255.0;  // the sky (SP:42-46)
      if (depth[texel] > 0.0) {
        double sum = 0.0;
        double weight = 0.0;
        for (int tap = 0; tap < 16; ++tap) {  // SP:56-66: from one texel before the centre to two after
          const int tap_x = std::clamp(x - 1 + (tap % 4), 0, half.width - 1);
          const int tap_y = std::clamp(y - 1 + (tap / 4), 0, half.height - 1);
          const size_t tap_texel = (static_cast<size_t>(tap_y) * half.width) + tap_x;
          if (SameSurface(depth[tap_texel], depth[texel], row_margin)) {
            sum += input.raw[tap_texel];
            weight += 1.0;
          }
        }
        steps = ((weight > 0.0) ? (sum / weight) : input.raw[texel]);  // SP:81
      }
      out.least[texel] = steps;
      out.texels[texel] = Unorm8(steps);
    }
  });
  out.most = out.least;
  return out;
}

struct Accumulated {
  Image ambient;
  Image history;  // the set this run writes
};

// UP:37-186 over the filtered image; `state` then holds this run as the last one.
inline Accumulated Temporal(const Input& input, const std::vector<uint8_t>& filtered, State* state, double* margin) {
  const Size& full = input.size;
  const Size half = HalfOf(full);
  std::vector<double> half_depth = DepthOfHalf(input);
  const uint32_t write = 1u - state->read;
  Accumulated out = {.ambient = {.texels = std::vector<uint8_t>(input.depth.size()),
                                 .least = std::vector<double>(input.depth.size()),
                                 .most = std::vector<double>(input.depth.size())},
                     .history = {.texels = state->history[write],
                                 .least = std::vector<double>(half_depth.size(), 1.0),
                                 .most = std::vector<double>(half_depth.size(), 0.0)}};
  // The mean of `image` over the four texels around a place on the half grid that `counts` lets in, by their bilinear
  // weights (UP:53-89 and :114-155); negative where none counts.
  const auto gather = [&](const std::vector<uint8_t>& image, double half_x, double half_y, const auto& counts) {
    const double base_x = std::floor(half_x);
    const double base_y = std::floor(half_y);
    const double part_x = half_x - base_x;
    const double part_y = half_y - base_y;
    double sum = 0.0;
    double total = 0.0;
    for (int down = 0; down < 2; ++down) {
      for (int right = 0; right < 2; ++right) {
        const int tap_x = std::clamp(static_cast<int>(base_x) + right, 0, half.width - 1);
        const int tap_y = std::clamp(static_cast<int>(base_y) + down, 0, half.height - 1);
        const size_t texel = (static_cast<size_t>(tap_y) * half.width) + tap_x;
        if (counts(texel)) {
          const double weight = ((right != 0) ? part_x : (1.0 - part_x)) * ((down != 0) ? part_y : (1.0 - part_y));
          sum += image[texel] * weight;
          total += weight;
        }
      }
    }
    return (total > 0.0) ? (sum / total) : -1.0;
  };
  ForRows(full.height, margin, [&](int y, double* row_margin) {
    for (int x = 0; x < full.width; ++x) {
      const size_t index = (static_cast<size_t>(y) * full.width) + x;
      const double depth = input.depth[index];
      if (depth <= 0.0) {  // UP:44-49: the G-buffer's 1 stays, no history written
        out.ambient.texels[index] = 255;
        out.ambient.least[index] = 255.0;
        out.ambient.most[index] = 255.0;
        continue;
      }
      const double now_x = ((x + 0.5) * 0.5) - 0.5;
      const double now_y = ((y + 0.5) * 0.5) - 0.5;
      double now = gather(filtered, now_x, now_y, [&](size_t texel) { return SameSurface(half_depth[texel], depth, row_margin); });
      if (now < 0.0) {  // UP:88-89
        const int under_x = std::clamp(static_cast<int>(std::floor(now_x)), 0, half.width - 1);
        const int under_y = std::clamp(static_cast<int>(std::floor(now_y)), 0, half.height - 1);
        now = filtered[(static_cast<size_t>(under_y) * half.width) + under_x];
      }
      const Motion& motion = input.motion[index];
      const double expected_z = (NEAR_Z / depth) + motion.z;  // UP:97-99
      const double place_x = x + 0.5 + motion.x;              // UP:92-94
      const double place_y = y + 0.5 + motion.y;
      const auto blended = [&](double last_x, double last_y) {
        if (!input.history || last_x < 0.0 || last_y < 0.0 || last_x >= full.width || last_y >= full.height) return now;  // UP:118
        const double kept = gather(state->history[state->read], (last_x * 0.5) - 0.5, (last_y * 0.5) - 0.5, [&](size_t texel) {
          const double last_depth = state->last_depth[texel];
          if (last_depth <= 0.0) return false;
          // UP:137-142.
          const double difference = std::abs(expected_z - (NEAR_Z / std::max(last_depth, 1e-7))) / std::max(std::abs(expected_z), 1e-4);
          *row_margin = std::min(*row_margin, std::abs(difference - 0.1));
          return difference < 0.1;
        });
        return std::clamp((kept >= 0.0) ? std::lerp(now, kept, TEMPORAL_ALPHA) : now, 0.0, 255.0);  // UP:154-164
      };
      double least = blended(place_x, place_y);
      double most = least;
      out.ambient.texels[index] = Unorm8(least);
      if (input.place_error > 0.0) {
        // Between two texel centres the blend is monotone along each axis, so its range over the square stands at the
        // corners of the parts the centres' lines cut it into. Around a line, at two distances and on it: where the texel
        // on it does not count, the others' tiny weights alone decide, and on the line there are none (no history).
        const auto places = [&](double place) {
          std::vector<double> all = {place - input.place_error, place + input.place_error};
          const double line = (std::round((place - 1.0) * 0.5) * 2.0) + 1.0;
          if (std::abs(line - place) < input.place_error) all.insert(all.end(), {line - 1e-6, line - 1e-10, line, line + 1e-10, line + 1e-6});
          return all;
        };
        const std::vector<double> places_y = places(place_y);
        for (const double last_x : places(place_x)) {
          for (const double last_y : places_y) {
            const double moved = blended(last_x, last_y);
            least = std::min(least, moved);
            most = std::max(most, moved);
          }
        }
      }
      out.ambient.least[index] = least;
      out.ambient.most[index] = most;
      if (FullOfHalf(x / 2, y / 2, full) == std::array<int, 2>{x, y}) {  // UP:181-185
        const size_t texel = (static_cast<size_t>(y / 2) * half.width) + (x / 2);
        out.history.texels[texel] = out.ambient.texels[index];
        out.history.least[texel] = least;
        out.history.most[texel] = most;
      }
    }
  });
  state->history[write] = out.history.texels;
  state->last_depth = std::move(half_depth);
  state->read = write;
  return out;
}

}  // namespace rtxpt_ao
