/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// forward_surface.hlsli in doubles: the surface a solid forward draw of the game writes into surface_export.hpp's two targets.
#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace tw_test {

struct ForwardSurface {
  float depth = 0.f;  // 0: nothing drawn
  std::array<double, 3> normal = {};
  std::array<double, 3> triangle_normal = {};  // 0: none, or a mark in its place (`face`)
  uint32_t face = 0;                           // as written
  std::array<double, 3> albedo = {};
  std::array<double, 3> specular = {};
  double roughness = 0.;
  std::array<double, 4> coded_specular = {};  // the specular colour and the roughness as stored, to the power 1 / 2.2
  double fog_share = 0.;
  double reflectance = 0.;
  double alpha = 0.;
};

inline std::array<double, 3> ForwardOctahedron(uint32_t packed) {
  double x = ((packed & 0xFFFFu) * (2. / 65534.)) - 1.;
  double y = ((packed >> 16) * (2. / 65534.)) - 1.;
  const double z = 1. - std::abs(x) - std::abs(y);
  const double below = std::clamp(-z, 0., 1.);
  x += (x >= 0. ? -below : below);
  y += (y >= 0. ? -below : below);
  const double length = std::sqrt((x * x) + (y * y) + (z * z));
  return {x / length, y / length, z / length};
}

// The other way round, cut off [NV: Donut utils.hlsli ndirToOctUnorm32].
inline uint32_t PackForwardOctahedron(const std::array<double, 3>& normal) {
  const double sum = std::abs(normal[0]) + std::abs(normal[1]) + std::abs(normal[2]);
  std::array<double, 2> folded = {normal[0] / sum, normal[1] / sum};
  if (normal[2] < 0.) folded = {std::copysign(1. - std::abs(folded[1]), folded[0]), std::copysign(1. - std::abs(folded[0]), folded[1])};
  const auto bits = [](double value) { return static_cast<uint32_t>(std::clamp((value * 0.5) + 0.5, 0., 1.) * 65534.); };
  return bits(folded[0]) | (bits(folded[1]) << 16);
}

inline ForwardSurface UnpackForwardSurface(const std::array<uint32_t, 4>& material, const std::array<uint32_t, 2>& drawn) {
  ForwardSurface surface = {.depth = std::bit_cast<float>(drawn[0]), .normal = ForwardOctahedron(material[0]), .face = material[1]};
  if (surface.face != 0u && surface.face < 0xFFFF0000u) surface.triangle_normal = ForwardOctahedron(surface.face);
  surface.albedo = {(material[2] & 2047u) / 2047., ((material[2] >> 11) & 2047u) / 2047., (material[2] >> 22) / 1023.};
  for (size_t part = 0; part < 4; ++part) surface.coded_specular[part] = ((material[3] >> (8 * part)) & 255u) / 255.;
  for (size_t part = 0; part < 3; ++part) surface.specular[part] = std::pow(surface.coded_specular[part], 2.2);
  surface.roughness = std::pow(surface.coded_specular[3], 2.2);
  surface.fog_share = (drawn[1] & 0xFFFFu) / 65535.;
  surface.reflectance = ((drawn[1] >> 16) & 255u) / 255.;
  surface.alpha = (drawn[1] >> 24) / 255.;
  return surface;
}

}  // namespace tw_test
