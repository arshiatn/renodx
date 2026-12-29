/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The filtered sky (src/games/twattila/sky_filter.hlsli) reckoned on the processor, for tw_ssr_nvidia: NVIDIA's 64 draws written again in
// doubles from her method's numbers (RTXPT 1.9.0 CubemapProcessing.hlsl:97-157, EnvMapBaker.cpp:310, :818-878), the exact mean of the
// lobe over every texel beside them, and the bars both the card's levels and these are judged by.
// NVIDIA room: looked at N\z594's review, section 1: MetalRoughSpheresNoTextures shows a finished picture, not a filter's level, and needs
// rays. So: her draws and the exact mean, over the game's own saved skies (run.ps1 -Skies; never in the repository) and one of ours.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <functional>
#include <numbers>
#include <string>
#include <vector>

namespace tw_sky {

using Vector = std::array<double, 3>;
using Rgba = std::array<float, 4>;

constexpr uint32_t SIDE = 256;
constexpr uint32_t LEVELS = 8;

inline double Dot(const Vector& a, const Vector& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

inline Vector Normal(Vector way) {
  const double length = std::sqrt(Dot(way, way));
  for (double& part : way) part /= length;
  return way;
}

// D3D11's faces; `u` and `v` from -1 to 1.
inline Vector Along(uint32_t face, double u, double v) {
  const std::array<Vector, 6> ways = {{{1., -v, -u}, {-1., -v, u}, {u, 1., v}, {u, -1., -v}, {u, -v, 1.}, {-u, -v, -1.}}};
  return ways[face];
}

inline Vector TexelWay(uint32_t side, size_t index) {
  const uint32_t face = static_cast<uint32_t>(index / (size_t{side} * side));
  const uint32_t y = static_cast<uint32_t>(index / side % side);
  const uint32_t x = static_cast<uint32_t>(index % side);
  return Normal(Along(face, (x + 0.5) * 2. / side - 1., (y + 0.5) * 2. / side - 1.));
}

// The solid angle of a texel.
inline double Solid(uint32_t side, size_t index) {
  const double u = (index % side + 0.5) * 2. / side - 1.;
  const double v = (index / side % side + 0.5) * 2. / side - 1.;
  return std::pow(1. + u * u + v * v, -1.5) * 4. / (double{static_cast<double>(side)} * side);
}

// One level of a cube, face behind face, row by row; read as the card does, over the faces' edges.
class Level {
 public:
  Level() = default;
  Level(uint32_t side, std::vector<Rgba> texels) : side_(side), texels_(std::move(texels)), padded_(size_t{side + 2} * (side + 2) * 6) {
    for (uint32_t face = 0; face < 6; ++face) {
      for (uint32_t y = 0; y < side + 2; ++y) {
        for (uint32_t x = 0; x < side + 2; ++x) {
          const Place place = Find(Along(face, (x - 0.5) * 2. / side - 1., (y - 0.5) * 2. / side - 1.));
          const auto whole = [side](double at) { return static_cast<size_t>(std::clamp(at, 0., side - 1.)); };
          padded_[At(face, x, y)] = texels_[(size_t{place.face} * side + whole(place.y)) * side + whole(place.x)];
        }
      }
    }
  }
  [[nodiscard]] uint32_t Side() const { return side_; }
  [[nodiscard]] const std::vector<Rgba>& Texels() const { return texels_; }
  [[nodiscard]] std::array<double, 4> Read(const Vector& way) const {
    const Place place = Find(way);
    const double x = place.x + 0.5;
    const double y = place.y + 0.5;
    const auto left = static_cast<uint32_t>(std::clamp(std::floor(x), 0., double(side_)));
    const auto top = static_cast<uint32_t>(std::clamp(std::floor(y), 0., double(side_)));
    const double part_x = x - left;
    const double part_y = y - top;
    std::array<double, 4> sum = {};
    for (uint32_t corner = 0; corner < 4; ++corner) {
      const Rgba& texel = padded_[At(place.face, left + (corner & 1u), top + (corner >> 1u))];
      const double weight = ((corner & 1u) != 0u ? part_x : 1. - part_x) * ((corner >> 1u) != 0u ? part_y : 1. - part_y);
      for (int k = 0; k < 4; ++k) sum[k] += texel[k] * weight;
    }
    return sum;
  }

 private:
  struct Place {
    uint32_t face;
    double x, y;  // in texels
  };
  [[nodiscard]] Place Find(const Vector& way) const {
    const Vector size = {std::abs(way[0]), std::abs(way[1]), std::abs(way[2])};
    const int axis = (size[0] >= size[1] && size[0] >= size[2]) ? 0 : ((size[1] >= size[2]) ? 1 : 2);
    const uint32_t face = static_cast<uint32_t>(axis) * 2u + (way[axis] >= 0. ? 0u : 1u);
    const std::array<std::array<double, 2>, 6> on = {{{-way[2], -way[1]}, {way[2], -way[1]}, {way[0], way[2]}, {way[0], -way[2]}, {way[0], -way[1]}, {-way[0], -way[1]}}};
    return {.face = face, .x = (on[face][0] / size[axis] + 1.) / 2. * side_, .y = (on[face][1] / size[axis] + 1.) / 2. * side_};
  }
  [[nodiscard]] size_t At(uint32_t face, uint32_t x, uint32_t y) const { return (size_t{face} * (side_ + 2) + y) * (side_ + 2) + x; }
  uint32_t side_ = 0;
  std::vector<Rgba> texels_;
  std::vector<Rgba> padded_;
};

// What a planted fault changes.
struct Form {
  uint32_t coarsest = 5;       // the source's last level
  bool sky_limit = true;       // the limit on the sky alone; else on the mixed colour
  bool held = true;            // y at 0 or more
  bool share = true;           // the map's share in a
  int32_t shift = 0;           // the lobe of another level
};

inline Level Hold(const Level& cube, const Form& form = {}) {
  std::vector<Rgba> texels(cube.Texels().size());
  for (size_t index = 0; index < texels.size(); ++index) {
    const Vector way = TexelWay(cube.Side(), index);
    const double ground = std::clamp(-way[1], 0., 1.);
    const auto sky = cube.Read({way[0], form.held ? std::max(way[1], 0.) : way[1], way[2]});
    for (int k = 0; k < 3; ++k) texels[index][k] = static_cast<float>(sky[k] * (1. - ground));
    texels[index][3] = form.share ? static_cast<float>(ground) : 0.f;
  }
  return {cube.Side(), std::move(texels)};
}

inline std::vector<Level> Plain(const Level& held, uint32_t coarsest) {
  std::vector<Level> levels = {held};
  while (levels.size() <= coarsest) {
    const Level& from = levels.back();
    const uint32_t side = from.Side() / 2;
    std::vector<Rgba> texels(size_t{side} * side * 6);
    for (size_t index = 0; index < texels.size(); ++index) {
      const size_t face = index / (size_t{side} * side);
      const size_t y = index / side % side;
      const size_t x = index % side;
      std::array<double, 4> sum = {};
      double weights = 0.;
      for (size_t corner = 0; corner < 4; ++corner) {
        const size_t at = (face * from.Side() + y * 2 + (corner >> 1)) * from.Side() + x * 2 + (corner & 1);
        const double weight = Solid(from.Side(), at);
        for (int k = 0; k < 4; ++k) sum[k] += from.Texels()[at][k] * weight;
        weights += weight;
      }
      for (int k = 0; k < 4; ++k) texels[index][k] = static_cast<float>(sum[k] / weights);
    }
    levels.emplace_back(side, std::move(texels));
  }
  return levels;
}

inline std::array<double, 4> ReadBetween(const std::vector<Level>& levels, const Vector& way, double level) {
  level = std::clamp(level, 0., levels.size() - 1.);
  const auto fine = static_cast<size_t>(level);
  auto sum = levels[fine].Read(way);
  if (const double part = level - fine; part > 0.) {
    const auto coarse = levels[fine + 1].Read(way);
    for (int k = 0; k < 4; ++k) sum[k] += (coarse[k] - sum[k]) * part;
  }
  return sum;
}

// NVIDIA's 64 draws at level `level` round `normal`.
inline std::array<double, 4> Draws(const std::vector<Level>& source, const Vector& normal, uint32_t level, const Form& form = {}) {
  constexpr uint32_t DRAWS = 64;
  constexpr double PI = std::numbers::pi;
  const double rough = std::max(double(level) + form.shift, 0.) / (LEVELS - 1);
  const double a2 = std::pow(rough, 4.);
  const double side = (normal[2] >= 0.) ? 1. : -1.;
  const double a = -1. / (side + normal[2]);
  const double b = normal[0] * normal[1] * a;
  const Vector tangent = {1. + side * normal[0] * normal[0] * a, side * b, -side * normal[0]};
  const Vector bitangent = {b, side + normal[1] * normal[1] * a, -normal[1]};
  const auto around = ReadBetween(source, normal, 5.);
  std::array<double, 4> sum = {};
  double weights = 0.;
  for (uint32_t index = 0; index < DRAWS; ++index) {
    const double angle = 2. * PI * index / DRAWS;
    double rank = 0.;
    for (uint32_t bit = 0; bit < 6; ++bit) rank += ((index >> bit) & 1u) * std::exp2(-1. - bit);
    rank *= 0.9;
    const double cosine = std::sqrt((1. - rank) / (1. + (a2 - 1.) * rank));
    const double sine = std::sqrt(std::max(1. - cosine * cosine, 0.));
    const Vector way = {2. * cosine * std::cos(angle) * sine, 2. * cosine * std::sin(angle) * sine, 2. * cosine * cosine - 1.};
    if (way[2] <= 0.) continue;
    const double density = a2 / std::max(PI * std::pow(cosine * cosine * (a2 - 1.) + 1., 2.), 1e-4);
    const double at = 0.5 * std::log2(4. * PI / (DRAWS * density + 1e-4) / (4. * PI / (6. * SIDE * SIDE)));
    Vector world = {};
    for (int k = 0; k < 3; ++k) world[k] = way[0] * tangent[k] + way[1] * bitangent[k] + way[2] * normal[k];
    auto drawn = ReadBetween(source, world, std::clamp(at, 0., double(level)));
    for (int k = 0; k < 3; ++k) {
      drawn[k] = std::min(drawn[k], form.sky_limit ? 4. * around[k] / std::max(1. - around[3], 1e-3) * (1. - drawn[3]) : 4. * around[k]);
    }
    for (int k = 0; k < 4; ++k) sum[k] += drawn[k] * way[2];
    weights += way[2];
  }
  for (double& part : sum) part /= weights;
  return sum;
}

// The same mean by every texel of the held copy: the lobe out to the same share of its draws.
inline std::array<double, 4> Exact(const Level& held, const Vector& normal, uint32_t level) {
  static const auto WAYS = [] {
    std::vector<std::array<float, 4>> ways(size_t{SIDE} * SIDE * 6);
    for (size_t index = 0; index < ways.size(); ++index) {
      const Vector way = TexelWay(SIDE, index);
      ways[index] = {static_cast<float>(way[0]), static_cast<float>(way[1]), static_cast<float>(way[2]), static_cast<float>(Solid(SIDE, index))};
    }
    return ways;
  }();
  const double a2 = std::pow(double(level) / (LEVELS - 1), 4.);
  const double least = (1. - 0.9) / (1. + (a2 - 1.) * 0.9);  // n.h squared of the draw at the share 0.9
  std::array<double, 4> sum = {};
  double weights = 0.;
  for (size_t index = 0; index < WAYS.size(); ++index) {
    const auto& way = WAYS[index];
    const double facing = way[0] * normal[0] + way[1] * normal[1] + way[2] * normal[2];
    const double half = (1. + facing) / 2.;  // n.h squared
    if (facing <= 0. || half < least) continue;
    const double weight = facing * way[3] / std::pow(half * (a2 - 1.) + 1., 2.);
    for (int k = 0; k < 4; ++k) sum[k] += held.Texels()[index][k] * weight;
    weights += weight;
  }
  for (double& part : sum) part /= weights;
  return sum;
}

inline double Light(const std::array<double, 4>& colour) { return 0.2126 * colour[0] + 0.7152 * colour[1] + 0.0722 * colour[2]; }

// The exact mean at some texels of each level, their light at least a hundredth of the sky's mean.
struct Truth {
  struct Texel {
    size_t index = 0;
    bool above = false;
    std::array<double, 4> value = {};
  };
  std::array<std::vector<Texel>, LEVELS> levels;
};

inline Truth ExactMeans(const Level& held, uint32_t texels_a_level) {
  Truth truth;
  uint32_t noise = 1;
  for (uint32_t level = 1; level < LEVELS; ++level) {
    const uint32_t side = SIDE >> level;
    const size_t all = size_t{side} * side * 6;
    for (size_t turn = 0; turn < std::min<size_t>(all, texels_a_level); ++turn) {
      noise = noise * 1664525u + 1013904223u;
      const size_t index = (all <= texels_a_level) ? turn : static_cast<size_t>((uint64_t{noise} * all) >> 32);
      const Vector normal = TexelWay(side, index);
      truth.levels[level].push_back({.index = index, .above = normal[1] > 0., .value = Exact(held, normal, level)});
    }
  }
  return truth;
}

struct Judged {
  bool passes = true;
  std::string text;
};

// S2 and S3 at one level. `read(texel's index)`: the filter's own value there.
inline Judged JudgeLevel(const Truth& truth, uint32_t level, const std::function<std::array<double, 4>(size_t)>& read) {
  std::array<double, 2> mean = {}, worst = {}, light = {}, exact = {}, count = {};
  double share_mean = 0.;
  double share_worst = 0.;
  for (const auto& texel : truth.levels[level]) {
    const auto got = read(texel.index);
    const size_t half = texel.above ? 0 : 1;
    const double apart = std::abs(Light(got) - Light(texel.value)) / std::max(Light(texel.value), 1e-9);
    const double weight = Solid(SIDE >> level, texel.index);
    mean[half] += apart;
    worst[half] = std::max(worst[half], apart);
    light[half] += Light(got) * weight;
    exact[half] += Light(texel.value) * weight;
    count[half] += 1.;
    share_mean += std::abs(got[3] - texel.value[3]) / static_cast<double>(truth.levels[level].size());
    share_worst = std::max(share_worst, std::abs(got[3] - texel.value[3]));
  }
  const double mean_bar = (level <= 5) ? 0.01 : 0.025;
  const double worst_bar = (level <= 5) ? 0.045 : 0.05;
  Judged judged;
  for (size_t half = 0; half < 2; ++half) {
    mean[half] /= std::max(count[half], 1.);
    const double sum = light[half] / std::max(exact[half], 1e-9);
    judged.passes = judged.passes && mean[half] <= mean_bar && worst[half] <= worst_bar && sum >= 0.985 && sum <= 1.01;
    judged.text += std::format("{} the horizon mean {:.2f} % worst {:.2f} %, light x {:.4f}; ", half == 0 ? "above" : "below", 100. * mean[half], 100. * worst[half], sum);
  }
  judged.passes = judged.passes && share_mean <= 0.004 && share_worst <= 0.012;
  judged.text += std::format("the map's share off by {:.4f}, worst {:.4f}", share_mean, share_worst);
  return judged;
}

// A sky of ours, as the game's are: a bright rim, a glow, black a few rows below the horizon.
inline Level OwnSky(uint32_t side = SIDE) {
  std::vector<Rgba> texels(size_t{side} * side * 6);
  const Vector glow = Normal({0.6, 0.5, 0.3});
  for (size_t index = 0; index < texels.size(); ++index) {
    const Vector way = TexelWay(side, index);
    const double rim = std::exp(-6. * std::max(way[1], 0.)) * (1. + 0.5 * way[0]);
    const double shine = std::pow(std::max(Dot(way, glow), 0.), 12.);
    const double left = std::clamp(1. + way[1] / 0.09, 0., 1.);
    texels[index] = {static_cast<float>((0.25 + 0.9 * rim + 0.8 * shine) * left), static_cast<float>((0.4 + 0.8 * rim + 0.65 * shine) * left),
                     static_cast<float>((0.8 + 0.5 * rim + 0.45 * shine) * left), 1.f};
  }
  return {side, std::move(texels)};
}

}  // namespace tw_sky
