/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The paths' sky as one map (rt_env.hlsli) for a test's picture: the cube, the importance map and the record that rt_env_bake.hlsl makes in
// the game, made here from a sky of the test's own.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "./gpu.hpp"
#include "./picture.hpp"

namespace tw_rt_pt {

class SkyMap {
 public:
  // rt_env.hlsli ENV_FORM_*. GAME_LOOK: a smooth sky, 0.3 to 1.5, that each surface scales to the game's own ambient (Picture::sky_cube).
  // NVIDIA: the map as it is, one side of it over 40 times as bright as the rest.
  // NONE: a map was asked for and the card has none, for the game's colours are not known (rt_env_bake.hlsl FitMain); nothing reads its texels.
  enum class Form : uint32_t { NONE = 0,
                               GAME_LOOK = 1,
                               NVIDIA = 2 };

  // `even`: 1 on every side.
  SkyMap(Gpu* gpu, Form form, bool even = false) {
    record_.form = static_cast<uint32_t>(form);
    if (!even) {
      record_.linear_part = {{{0.25f, 0.25f, 0.25f, 0.f}, {0.4f, 0.4f, 0.4f, 0.f}, {-0.1f, -0.1f, -0.1f, 0.f}}};
      record_.quadratic = {{{0.2f, 0.2f, 0.2f, 0.f}, {-0.3f, -0.3f, -0.3f, 0.f}, {0.1f, 0.1f, 0.1f, 0.f}}};
    }
    constexpr uint32_t SIDE = 64;
    cube_ = gpu->Texture(SIDE, SIDE, DXGI_FORMAT_R32G32B32A32_FLOAT, 6);
    std::vector<Row4> texels(size_t{SIDE} * SIDE);
    for (uint32_t face = 0; face < 6; ++face) {
      for (uint32_t texel = 0; texel < texels.size(); ++texel) {
        const double right = ((2. * (texel % SIDE)) + 1.) / SIDE - 1.;
        const double up = 1. - (((2. * (texel / SIDE)) + 1.) / SIDE);
        const std::array<Vector, 6> toward = {{{1., up, -right}, {-1., up, right}, {right, 1., -up}, {right, -1., up}, {right, up, 1.}, {-right, up, -1.}}};
        const double length = std::hypot(1., right, up);
        const std::array<double, 3> light = Light({toward[face][0] / length, toward[face][1] / length, toward[face][2] / length});
        texels[texel] = {static_cast<float>(light[0]), static_cast<float>(light[1]), static_cast<float>(light[2]), 1.f};
      }
      gpu->Fill(cube_.Get(), face, texels.data(), sizeof(Row4));
    }
    // As the bake weighs a texel [NV: RTXPT EnvMapImportanceSamplingBaker.hlsl], by its middle; every coarser level the mean of four.
    constexpr uint32_t MIPS = 11;
    uint32_t side = 1u << (MIPS - 1);
    importance_ = gpu->Texture(side, side, DXGI_FORMAT_R32_FLOAT, 1, MIPS);
    std::vector<float> level(size_t{side} * side);
    for (uint32_t texel = 0; texel < level.size(); ++texel) {
      const std::array<double, 3> light = Light(Direction((texel % side + 0.5) / side, (texel / side + 0.5) / side));
      level[texel] = static_cast<float>(0.5 * ((light[0] * (0.2126 + (1. / 3.))) + (light[1] * (0.7152 + (1. / 3.))) + (light[2] * (0.0722 + (1. / 3.)))));
    }
    for (uint32_t mip = 0; mip < MIPS; ++mip) {
      gpu->Fill(importance_.Get(), mip, level.data(), sizeof(float));
      side = std::max(side / 2, 1u);
      std::vector<float> coarser(size_t{side} * side);
      for (uint32_t texel = 0; mip + 1 < MIPS && texel < coarser.size(); ++texel) {
        const size_t first = (size_t{texel / side} * side * 4) + ((texel % side) * size_t{2});
        coarser[texel] = 0.25f * (level[first] + level[first + 1] + level[first + (size_t{side} * 2)] + level[first + (size_t{side} * 2) + 1]);
      }
      level = std::move(coarser);
    }
    fit_ = gpu->Upload(&record_, sizeof(record_));
  }

  void HangOver(Picture* picture) const {
    picture->added["env_map"] = {.resource = cube_.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT};
    picture->added["env_importance"] = {.resource = importance_.Get(), .format = DXGI_FORMAT_R32_FLOAT};
    picture->added["env_fit"] = {.resource = fit_.Get(), .elements = 1, .stride = sizeof(Record)};
  }

 private:
  using Vector = std::array<double, 3>;
  struct Record {  // rt_env.hlsli EnvFit
    std::array<uint32_t, 2> changed = {};
    uint32_t form = 0;
    float scale = 1.f;
    Row4 base = {1.f, 1.f, 1.f, 0.f};
    std::array<Row4, 3> linear_part = {};
    std::array<Row4, 3> quadratic = {};
    std::array<Row4, 3> crossed = {};
    std::array<uint32_t, 4> picture = {};
    std::array<Row4, 6> cube = {};
  };
  static_assert(sizeof(Record) == 288);

  // rt_env.hlsli EnvDirection in doubles.
  static Vector Direction(double x, double y) {
    const std::array<double, 2> p = {(2. * x) - 1., (2. * y) - 1.};
    const double past_diagonal = 1. - std::abs(p[0]) - std::abs(p[1]);
    const double radius = 1. - std::abs(past_diagonal);
    const double angle = (radius > 0.) ? (((std::abs(p[1]) - std::abs(p[0])) / radius) + 1.) * 0.785398163397448 : 0.;
    const double across = radius * std::sqrt(2. - (radius * radius));
    return {std::copysign(std::cos(angle) * across, p[0]), std::copysign(std::sin(angle) * across, p[1]), std::copysign(1. - (radius * radius), past_diagonal)};
  }
  std::array<double, 3> Light(const Vector& direction) const {
    if (record_.form == static_cast<uint32_t>(Form::NVIDIA)) {
      constexpr Vector BRIGHT = {0.37139068, 0.55708601, 0.74278135};
      const double side = std::pow(std::max((direction[0] * BRIGHT[0]) + (direction[1] * BRIGHT[1]) + (direction[2] * BRIGHT[2]), 0.), 16.);
      return {0.6 + (36. * side), 0.8 + (32. * side), 1. + (24. * side)};
    }
    std::array<double, 3> light;
    for (size_t channel = 0; channel < light.size(); ++channel) {
      light[channel] = record_.base[channel];
      for (size_t axis = 0; axis < 3; ++axis) light[channel] += ((record_.quadratic[axis][channel] * direction[axis]) + record_.linear_part[axis][channel]) * direction[axis];
    }
    return light;
  }

  Record record_;
  ComPtr<ID3D12Resource> cube_, importance_, fit_;
};

}  // namespace tw_rt_pt
