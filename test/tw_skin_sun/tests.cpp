/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Coloured Skin Shadows' drawn point (R-3046): rt_skin_point.hlsli read as C++ against Burley's profile summed here on its own, in double.
// Bars, written before the first run, .005 each:
// - the mean weight over the points is 1 in every colour (no light made or lost: skin far from a shadow's edge stays the game's);
// - at a straight edge between sun and shadow the red light 1, 3, 5 and 8 mm inside the shadow is the profile's: the sums below, and the
//   design's figures to their two digits (.01);
// - green and blue there: the sums;
// - weight / 8 in 10 bits, as the texture holds it, keeps the mean;
// - no weight of these skins above 8; black skin: the place itself, weight 1.
// tests.py builds this once with the file and once with each planted fault in a copy of it, which must fail.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <numbers>

namespace hlsl {

struct float2 {
  float x;
  float y;
};

struct float3 {
  float r;
  float g;
  float b;
  float3() = default;
  float3(float value) : r(value), g(value), b(value) {}  // HLSL's own widening
  float3(float red, float green, float blue) : r(red), g(green), b(blue) {}
};

inline float3 operator+(float3 a, float3 b) { return {a.r + b.r, a.g + b.g, a.b + b.b}; }
inline float3 operator-(float3 a, float3 b) { return {a.r - b.r, a.g - b.g, a.b - b.b}; }
inline float3 operator*(float3 a, float3 b) { return {a.r * b.r, a.g * b.g, a.b * b.b}; }
inline float3 operator/(float3 a, float3 b) { return {a.r / b.r, a.g / b.g, a.b / b.b}; }
inline float dot(float3 a, float3 b) { return a.r * b.r + a.g * b.g + a.b * b.b; }
inline float3 abs(float3 a) { return {std::abs(a.r), std::abs(a.g), std::abs(a.b)}; }
inline float3 sqrt(float3 a) { return {std::sqrt(a.r), std::sqrt(a.g), std::sqrt(a.b)}; }
inline float3 exp(float3 a) { return {std::exp(a.r), std::exp(a.g), std::exp(a.b)}; }
inline float3 max(float3 a, float3 b) { return {std::max(a.r, b.r), std::max(a.g, b.g), std::max(a.b, b.b)}; }
inline float3 min(float3 a, float3 b) { return {std::min(a.r, b.r), std::min(a.g, b.g), std::min(a.b, b.b)}; }
inline float log(float a) { return std::log(a); }

#include "rt_skin_point.hlsli"

}  // namespace hlsl

namespace {

using Colour = std::array<double, 3>;

struct Skin {
  const char* name;
  Colour colour;
  std::array<double, 4> red;  // the design's, 1, 3, 5 and 8 mm inside the shadow
};
constexpr std::array<Skin, 3> SKINS = {{
    {"pale", {0.55, 0.33, 0.24}, {0.33, 0.19, 0.13, 0.07}},
    {"middle", {0.36, 0.18, 0.11}, {0.29, 0.14, 0.08, 0.04}},
    {"dark", {0.10, 0.05, 0.03}, {0.21, 0.07, 0.03, 0.01}},
}};
constexpr std::array<double, 4> INSIDE = {0.001, 0.003, 0.005, 0.008};
constexpr Colour SCATTER_RADIUS = {0.004, 0.0012, 0.0004};
constexpr double BAR = 0.005;
constexpr uint32_t POINTS = 1u << 22;

// The share of a colour's light that comes from past a straight edge `inside` away: 2 pi r R(r) / A over the arc of each ring there.
double PastTheEdge(double colour, double scatter_radius, double inside) {
  const double absorbed = std::abs(4.09712 + 4.20863 * colour - std::sqrt(9.59217 + 41.6808 * colour + 17.7126 * colour * colour));
  const double albedo = 0.88 * (1.0 - absorbed) / (1.0 + 1.5535 * absorbed);
  const double width = scatter_radius / (1.85 - albedo + 7.0 * std::pow(std::abs(albedo - 0.8), 3.0));
  const double end = inside + 60.0 * width;
  constexpr int STEPS = 200000;
  double sum = 0.0;
  for (int step = 0; step < STEPS; ++step) {
    const double radius = inside + (end - inside) * (step + 0.5) / STEPS;
    sum += (std::exp(-radius / width) + std::exp(-radius / (3.0 * width))) / (4.0 * width) * std::acos(inside / radius) / std::numbers::pi;
  }
  return sum * (end - inside) / STEPS;
}

}  // namespace

int main() {
  bool passed = true;
  const auto report = [&passed](bool ok, const char* skin, const char* what, double value, double wanted) {
    passed = passed && ok;
    std::printf("%s %-6s %-44s %.4f, wanted %.4f\n", ok ? "PASS" : "FAIL", skin, what, value, wanted);
  };
  for (const Skin& skin : SKINS) {
    Colour mean = {};
    Colour stored = {};
    std::array<Colour, 4> past = {};
    double most = 0.0;
    for (uint32_t index = 0; index < POINTS; ++index) {
      // Roberts' even sequence of three numbers.
      const auto even = [index](double step) { return std::fmod(0.5 + step * (index + 1.0), 1.0); };
      const hlsl::SkinPoint drawn = hlsl::DrawSkinPoint({float(skin.colour[0]), float(skin.colour[1]), float(skin.colour[2])},
                                                        {std::min(float(even(0.8191725133961645)), 0x1.fffffep-1f), std::min(float(even(0.6710436067037893)), 0x1.fffffep-1f)});
      const Colour weight = {drawn.weight.r, drawn.weight.g, drawn.weight.b};
      const double toward = drawn.radius * std::cos(2.0 * std::numbers::pi * even(0.5497004779019703));
      for (int channel = 0; channel < 3; ++channel) {
        mean[channel] += weight[channel] / POINTS;
        stored[channel] += std::round(std::min(weight[channel] / 8.0, 1.0) * 1023.0) / 1023.0 * 8.0 / POINTS;
        most = std::max(most, weight[channel]);
        for (size_t place = 0; place < INSIDE.size(); ++place) past[place][channel] += (toward > INSIDE[place]) ? weight[channel] / POINTS : 0.0;
      }
    }
    constexpr std::array<const char*, 3> NAMES = {"red", "green", "blue"};
    for (int channel = 0; channel < 3; ++channel) {
      char what[64];
      std::snprintf(what, sizeof(what), "mean weight, %s", NAMES[channel]);
      report(std::abs(mean[channel] - 1.0) <= BAR, skin.name, what, mean[channel], 1.0);
      std::snprintf(what, sizeof(what), "mean weight as stored, %s", NAMES[channel]);
      report(std::abs(stored[channel] - 1.0) <= BAR, skin.name, what, stored[channel], 1.0);
      for (size_t place = 0; place < INSIDE.size(); ++place) {
        const double wanted = PastTheEdge(skin.colour[channel], SCATTER_RADIUS[channel], INSIDE[place]);
        std::snprintf(what, sizeof(what), "%s %.0f mm inside the shadow", NAMES[channel], INSIDE[place] * 1000.0);
        report(std::abs(past[place][channel] - wanted) <= BAR, skin.name, what, past[place][channel], wanted);
        if (channel == 0) report(std::abs(past[place][0] - skin.red[place]) <= 0.01, skin.name, "  the design's figure", past[place][0], skin.red[place]);
      }
    }
    report(most <= 8.0, skin.name, "largest weight, at most 8", most, 8.0);
  }
  const hlsl::SkinPoint black = hlsl::DrawSkinPoint({0.f, 0.f, 0.f}, {0.3f, 0.6f});
  report(black.radius == 0.f && black.weight.r == 1.f && black.weight.g == 1.f && black.weight.b == 1.f, "black", "the place itself", black.radius, 0.0);
  std::printf("%s\n", passed ? "PASSED" : "NOT PASSED");
  return passed ? 0 : 1;
}
