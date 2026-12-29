/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Part F of tests.cpp (R-2586): the battle fog over Ray Reconstruction's two colour guides, worked out in double from a weather's own
// numbers (battlefog00's curve, not rt_fog_numbers' texels), and the guides' R11G11B10_FLOAT codes.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace fog_test {

struct Weather {
  std::array<float, 3> colour = {};
  float start = 0.f;
  float strength = 0.f;
  float scale = 0.f;
  float top = 0.f;
  float height_strength = 0.f;
  float clear_distance = 0.f;
  float blend = 0.f;
};

// The weathers of a table with the columns r, g, b, fog_distance_start, ... (empty: no such file).
inline std::vector<Weather> ReadWeathers(const std::string& path) {
  std::ifstream file(path);
  std::vector<std::string> names;
  std::vector<Weather> weathers;
  for (std::string line; std::getline(file, line);) {
    if (line.ends_with('\r')) line.pop_back();
    std::vector<std::string> cells;
    std::istringstream row(line);
    for (std::string cell; std::getline(row, cell, '\t');) cells.push_back(cell);
    if (names.empty()) {
      names = cells;
      continue;
    }
    cells.resize(names.size());
    const auto number = [&](const char* name) {
      const auto found = std::ranges::find(names, name);
      return (found == names.end()) ? NAN : static_cast<float>(std::atof(cells[found - names.begin()].c_str()));
    };
    weathers.push_back({.colour = {number("r"), number("g"), number("b")},
                        .start = number("fog_distance_start"),
                        .strength = number("fog_distance_strength"),
                        .scale = number("fog_distance_scale"),
                        .top = number("fog_height_top"),
                        .height_strength = number("fog_height_strength"),
                        .clear_distance = number("fog_clear_distance"),
                        .blend = number("fog_colour_blend")});
  }
  return weathers;
}

// What is not a number counts as 0, as the card's saturate has it.
inline double Saturate(double value) { return value > 0. ? std::min(value, 1.) : 0.; }

struct Fog {
  double opacity = 0.;
  double amount = 0.;
};

// battlefog00 over `way` metres, `across` of them level, that end at `height`; `strength`: the add-on's Fog Strength.
inline Fog GameFog(const Weather& weather, double strength, double way, double across, double height) {
  const double low = Saturate((weather.top - height) / weather.top);
  const double steps = 1.44269502 * (way / std::max(1000. * (1. - Saturate(weather.strength)), 1e-6) + (1. - Saturate(weather.start)) * 8. - 4.);
  const double amount = weather.height_strength * low * low * (3. - 2. * low) + Saturate(weather.scale - weather.scale / std::exp2(steps));
  const double share = across / std::max(0.001, static_cast<double>(weather.clear_distance));
  const double clear = share < 1. ? share : 1.;
  const double opacity = Saturate(clear * clear * (3. - 2. * clear) * amount);
  return {.opacity = (strength == 1.) ? opacity : 1. - std::pow(std::max(1. - opacity, 0.001), strength), .amount = amount};
}

// A guide's channel `k` (red and green 6 bits of mantissa, blue 5): neighbouring values have neighbouring codes. A store cuts toward
// zero [D3D11.3 functional spec 3.2.2].
inline uint32_t ToCode(double value, int k) {
  if (!(value > 0.)) return 0;
  const int bits = (k == 2) ? 5 : 6;
  const int exponent = std::max(std::ilogb(value), -14);
  return (static_cast<uint32_t>(exponent + 14) << bits) + static_cast<uint32_t>(std::ldexp(value, bits - exponent));
}

inline double FromCode(uint32_t code, int k) {
  const int bits = (k == 2) ? 5 : 6;
  const int exponent = std::max(static_cast<int>(code >> bits), 1);
  return std::ldexp(static_cast<double>(code - (static_cast<uint32_t>(exponent - 1) << bits)), exponent - 15 - bits);
}

inline uint32_t CodeOf(uint32_t texel, int k) { return (k == 2) ? (texel >> 22) : ((texel >> (11 * k)) & 2047u); }

// Both guides of some rows, as the texture holds them.
struct GuideWords {
  std::vector<uint32_t> diffuse, specular;
  bool operator==(const GuideWords&) const = default;
};

// RTX Remix's factor on the shine guide at a perceptual roughness [NV: dxvk-remix a437ee8 prepare_ray_reconstruction.comp.slang:87-92].
inline double ShineFactor(double roughness) { return 0.15 * std::pow(1. / (roughness + 0.1), 1.5); }

// The codes a pixel's guides (red, green, blue of the diffuse, then of the specular) may have after `factor` on the specular with its end at 1
// (none: Shine Detail off), then the fog; `Add` widens them.
struct Expected {
  std::array<std::pair<uint32_t, uint32_t>, 6> codes;
  bool fogged = false;

  Expected() { codes.fill({UINT32_MAX, 0u}); }

  void Add(uint32_t diffuse, uint32_t specular, const Fog& fog, const Weather& weather, std::optional<double> factor = {}) {
    const double left = 1. - fog.opacity;
    const auto widen = [&](int index, uint32_t code) {
      codes[index] = {std::min(codes[index].first, code), std::max(codes[index].second, code)};
    };
    const auto shine = [&](int k, double share) {
      const double value = FromCode(CodeOf(specular, k), k);
      return ToCode((factor ? Saturate(value * *factor) : value) * share, k);
    };
    constexpr double ROUNDING = 1e-6;  // on which side of 0.999 a single-precision number falls
    for (int k = 0; k < 3; ++k) {
      if (left >= 0.999 - ROUNDING) {
        widen(k, CodeOf(diffuse, k));
        widen(k + 3, shine(k, 1.));
      }
      if (left < 0.999 + ROUNDING) {
        const double sky = Saturate(2. * fog.amount * weather.blend);
        const double reflectance = std::clamp(weather.colour[k] + (1. - weather.colour[k]) * sky, 1. / 1023., 1.);
        widen(k, ToCode(reflectance * (1. - left) + FromCode(CodeOf(diffuse, k), k) * left, k));
        widen(k + 3, shine(k, left));
      }
    }
    fogged = fogged || left < 0.999;
  }

  // The largest distance of a channel from them, in codes.
  uint32_t Off(uint32_t diffuse, uint32_t specular) const {
    uint32_t worst = 0;
    for (int index = 0; index < 6; ++index) {
      const uint32_t code = CodeOf(index < 3 ? diffuse : specular, index % 3);
      const auto [low, high] = codes[index];
      worst = std::max({worst, code < low ? low - code : 0u, code > high ? code - high : 0u});
    }
    return worst;
  }
};

}  // namespace fog_test
