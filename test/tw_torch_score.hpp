/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

// NVIDIA's torch score written again for the tests of the picks that use it (twattila/sss_lights.cs_5_0.hlsl,
// rysesonofrome/torch_shadows.hpp) [NV: her Godot fork 49a825d, render_raytracing.cpp gather_lights :5443-5530, :5258-5267].

#include <algorithm>
#include <array>
#include <cmath>

namespace tw_torch_score {

// Of a light of `colour` and `place_reach` seen from the origin along +z, in metres.
inline float Score(const std::array<float, 4>& colour, const std::array<float, 4>& place_reach) {
  const auto& [x, y, z, reach] = place_reach;
  const float luminance = (colour[0] * 0.2126f) + (colour[1] * 0.7152f) + (colour[2] * 0.0722f);
  return luminance * reach * reach * std::lerp(0.05f, 1.f, std::clamp((z / 20.f) + 1.f, 0.f, 1.f)) / std::max((x * x) + (y * y) + (z * z), 0.01f);
}

// Two lights on the camera's axis and how many times the first's strength the second needs for the same score, worked out by
// hand: each asks for one term of the score.
struct Pair {
  const char* name;
  std::array<float, 3> first_colour;
  float first_ahead;  // metres, below 0 behind the camera
  std::array<float, 3> second_colour;
  float second_ahead;
  float equal;
};
inline constexpr std::array<float, 3> WHITE = {1.f, 1.f, 1.f};
inline constexpr std::array<Pair, 9> PAIRS = {{
    {"green, red", {0.f, 1.f, 0.f}, 10.f, {1.f, 0.f, 0.f}, 10.5f, 0.7152f / 0.2126f * 1.1025f},
    {"green, blue", {0.f, 1.f, 0.f}, 10.f, {0.f, 0.f, 1.f}, 10.5f, 0.7152f / 0.0722f * 1.1025f},
    {"0.3 m, 0.9 m", WHITE, 0.3f, WHITE, 0.9f, 9.f},
    {"0.05 m, 0.1 m", WHITE, 0.05f, WHITE, 0.1f, 1.f},
    {"5 m behind, 5 m ahead", WHITE, -5.f, WHITE, 5.f, 0.7625f},
    {"10 m behind, 10 m ahead", WHITE, -10.f, WHITE, 10.f, 0.525f},
    {"20 m behind, 20 m ahead", WHITE, -20.f, WHITE, 20.f, 0.05f},
    {"30 m behind, 30 m ahead", WHITE, -30.f, WHITE, 30.f, 0.05f},
    {"30 m behind, 60 m ahead", WHITE, -30.f, WHITE, 60.f, 0.2f},
}};
// The second light this many times as strong as an equal one: the first wins, then the second.
inline constexpr std::array<float, 2> SHARES = {0.98f, 1.02f};

}  // namespace tw_torch_score
