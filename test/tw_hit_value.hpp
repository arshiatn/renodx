/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What a surface that a ray met sends back by its own material, in doubles: the tests' own second writing of rt_material_slot.hlsli
// (tw_rt_chances, tw_rt_pt part hits).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

#include "./tw_lobe_shares.hpp"

namespace tw_hit {

constexpr double PI = 3.14159265358979323846;

using Vector = std::array<double, 3>;
inline double Dot(const Vector& a, const Vector& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline Vector Cross(const Vector& a, const Vector& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
inline Vector Scaled(const Vector& a, double scale) { return {a[0] * scale, a[1] * scale, a[2] * scale}; }
inline Vector Sum(const Vector& a, const Vector& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
inline Vector Unit(const Vector& a) { return Scaled(a, 1. / std::sqrt(Dot(a, a))); }

// The turn (0 to 1) of `direction` round `axis`, and its sine squared to it.
struct Around {
  explicit Around(const Vector& axis) : axis(Unit(axis)), tangent(Unit(Cross({0., 1., 0.}, this->axis))), bitangent(Cross(this->axis, tangent)) {}
  double Turn(const Vector& direction) const {
    const double turn = std::atan2(Dot(direction, bitangent), Dot(direction, tangent)) / (2. * PI);
    return turn - std::floor(turn);
  }
  double SineSquared(const Vector& direction) const {
    const Vector across = Cross(axis, direction);
    return Dot(across, across) / Dot(direction, direction);
  }
  Vector axis;
  Vector tangent;
  Vector bitangent;
};

// D G2 / (4 n.v), the shine's BRDF x cosine at F = 1 [Heitz 2014, the height-correlated G2].
inline double Shine(const Vector& view, const Vector& light, double alpha) {
  if (light[2] <= 0.) return 0.;
  const Vector half = Unit(Sum(view, light));
  const double sine_squared = half[0] * half[0] + half[1] * half[1];
  const double alpha_squared = alpha * alpha;
  const double base = sine_squared + alpha_squared * (1. - sine_squared);
  const auto lambda = [alpha_squared](double cosine) { return 0.5 * (std::sqrt(1. + alpha_squared * (1. - cosine * cosine) / (cosine * cosine)) - 1.); };
  return alpha_squared / (PI * base * base) / (1. + lambda(view[2]) + lambda(light[2])) / (4. * view[2]);
}

// A hit's material, and the light it sends back, f x cosine in luminance, written a second time from the sources rt_material_slot.hlsli names.
struct Hit {
  enum Kind : uint32_t { SOLID = 1, LEAF = 2, SHEET = 3 };  // SLOT_*
  std::string name;
  Kind kind = SOLID;
  Vector base = {0.5, 0.3, 0.2};
  double opacity = 1.;
  double leaf_light = 1.;
  bool with_shine = false;
  double roughness = 0.6;
  Vector f0 = {0.04, 0.04, 0.04};
  bool plain = false;
  double bent = 35.;  // degrees between the shading normal and the triangle's
  Vector normal = {};
  Vector face = {};
  Vector view = {};

  static constexpr double THROUGH = 0.35;
  double Through() const { return (kind == SHEET) ? THROUGH : 0.; }
  bool Mirror() const { return with_shine && !plain && roughness < 0.04; }
  static double Luminance(const Vector& colour) { return Dot(colour, {0.2126, 0.7152, 0.0722}); }

  // How the matte light and the shine share the light (tw_lobe_shares.hpp). The base colour is glTF's own: nothing to put back.
  tw_lobe::Split Share() const { return {roughness, std::max({f0[0], f0[1], f0[2]}), f0[1]}; }
  static double Brightness(const Vector& colour) { return std::sqrt((0.299 * colour[0] * colour[0]) + (0.587 * colour[1] * colour[1]) + (0.114 * colour[2] * colour[2])); }

  // Schlick, its far end 0 for a surface that does not shine. A mirror's shine: one bounce.
  Vector Fresnel(double cosine) const {
    const double rim = std::min(50. * f0[1], 1.);
    const double rise = std::pow(1. - cosine, 5.);
    return {f0[0] + (rim - f0[0]) * rise, f0[1] + (rim - f0[1]) * rise, f0[2] + (rim - f0[2]) * rise};
  }

  double Matte(const Vector& light) const {
    const double cosine = Dot(normal, light);
    if (cosine <= 0.) {
      if (kind == SOLID) return 0.;
      const double lobe = (with_shine && !plain) ? Share().Behind(Dot(normal, view)) : 1.;  // what the shine lets through
      if (kind == SHEET) return Luminance(base) * THROUGH * -cosine / PI * lobe;
      // The forest's leaf: colour x mix(0.25, 1, x^1.5), no cosine, no 1 / pi; over the far side 2 pi (0.25 + 0.3). Never more than the front leaves.
      Vector sent = {};
      for (size_t i = 0; i < 3; ++i) {
        const double whole = base[i] * Vector{0.85, 1.35, 0.45}[i] * leaf_light * (1.5 - 1.2 * opacity * opacity);
        sent[i] = std::min(whole, (1. - base[i]) / (2. * PI * 0.55)) * (0.25 + 0.75 * std::pow(-cosine, 1.5));
      }
      return Luminance(sent) * lobe;
    }
    if (kind == SOLID && Dot(face, light) <= 0.) return 0.;
    const double lobe = (with_shine && !plain) ? Share().Front(Dot(normal, view), cosine) : 1.;  // what the shine leaves
    return Luminance(base) * (1. - Through()) * cosine / PI * lobe;
  }

  double Value(const Vector& light) const {
    double value = Matte(light);
    const double cosine = Dot(normal, light);
    if (!with_shine || plain || Mirror() || cosine <= 0. || (kind == SOLID && Dot(face, light) <= 0.)) return value;
    const Around frame(normal);
    const auto local = [&frame](const Vector& a) { return Vector{Dot(a, frame.tangent), Dot(a, frame.bitangent), Dot(a, frame.axis)}; };
    const double alpha = roughness * roughness;
    const double shine = Shine(local(view), local(light), alpha);
    // With the light that bounces between the facets, the metal's part by its own F0.
    const double metal = tw_lobe::MetalOf(0.96 * Brightness(base), Brightness(f0));
    const double single = tw_lobe::Lobe::Of(roughness).At(Dot(normal, view)).whole;
    return value + shine * Luminance(tw_lobe::Fresnel(f0, f0[1], metal, single, Dot(view, Unit(Sum(view, light)))));
  }
};

}  // namespace tw_hit
