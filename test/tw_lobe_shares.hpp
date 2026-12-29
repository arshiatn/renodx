/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// How a surface's matte light and its shine share the light, in doubles: the tests' own second writing of ../src/games/twattila/
// material_shine.hlsli MaterialSplitOf from its sources (Kulla and Conty 2017, Turquin 2019, NVIDIA's vk_gltf_renderer 2026.12), without its
// table and its fitted means: every number here is a sum over the lobe.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <numbers>
#include <vector>

namespace tw_lobe {

// What the lobe sends back with a Fresnel of 1, and the part of it that (1 - v.h)^5 carries.
struct Shares {
  double whole = 0.;
  double rise = 0.;
};

// STEPS x STEPS half vectors spaced by the facets' own density, closer toward the grazing ones. Under a roughness of 0.04 a mirror.
inline Shares SharesAt(double roughness, double cosine) {
  if (roughness < 0.04) return {.whole = 1., .rise = std::pow(1. - cosine, 5.)};
  constexpr uint32_t STEPS = 128;
  const double alpha = roughness * roughness;
  const auto masking = [&](double toward) { return 0.5 * (std::sqrt(1. + (alpha * alpha * (1. - (toward * toward)) / (toward * toward))) - 1.); };
  const double side = std::sqrt(1. - (cosine * cosine));
  Shares shares;
  for (uint32_t row = 0; row < STEPS; ++row) {
    const double rest = 1. - ((row + 0.5) / STEPS);
    const double share = 1. - (rest * rest);
    const double facet = std::sqrt((1. - share) / (1. + (((alpha * alpha) - 1.) * share)));
    const double sine = std::sqrt(std::max(1. - (facet * facet), 0.));
    for (uint32_t column = 0; column < STEPS; ++column) {
      const double v_dot_h = (side * sine * std::cos((column + 0.5) * 2. * std::numbers::pi / STEPS)) + (cosine * facet);
      const double light = (2. * v_dot_h * facet) - cosine;
      if (v_dot_h <= 0. || light < 1e-6) continue;
      const double weight = 2. * rest * v_dot_h / ((1. + masking(cosine) + masking(light)) * cosine * facet * STEPS * STEPS);
      shares.whole += weight;
      shares.rise += weight * std::pow(1. - v_dot_h, 5.);
    }
  }
  return shares;
}

// The shares of one roughness at every cosine, straight between places even over its square root, and their means over the view.
class Lobe {
 public:
  explicit Lobe(double roughness) : places_(PLACES + 1) {
    for (size_t place = 0; place <= PLACES; ++place) {
      const double root = std::max(static_cast<double>(place), 0.05) / PLACES;
      places_[place] = SharesAt(roughness, root * root);
      // 2 c dc = 4 root^3 d(root), its ends half.
      const double weight = 4. * root * root * root / PLACES * ((place == 0 || place == PLACES) ? 0.5 : 1.);
      mean_.whole += weight * places_[place].whole;
      mean_.rise += weight * places_[place].rise;
    }
  }
  [[nodiscard]] Shares At(double cosine) const {
    const double at = std::sqrt(std::clamp(cosine, 0., 1.)) * PLACES;
    const size_t low = std::min(static_cast<size_t>(at), PLACES - 1);
    const double part = at - static_cast<double>(low);
    return {.whole = std::lerp(places_[low].whole, places_[low + 1].whole, part), .rise = std::lerp(places_[low].rise, places_[low + 1].rise, part)};
  }
  [[nodiscard]] const Shares& Mean() const { return mean_; }
  // Made once for each roughness, by every thread for itself.
  static const Lobe& Of(double roughness) {
    thread_local std::map<double, Lobe> lobes;
    return lobes.try_emplace(roughness, roughness).first->second;
  }

 private:
  static constexpr size_t PLACES = 256;
  std::vector<Shares> places_;
  Shares mean_;
};

// A surface with a shine: the part without metal has at most an F0 of 0.04, `f0` is the largest colour's, `green` tells the far end.
struct Split {
  const Lobe* lobe = nullptr;
  double f0 = 0.;
  double f90 = 0.;

  Split(double roughness, double largest_f0, double green) : lobe(&Lobe::Of(roughness)), f0(std::min(largest_f0, 0.04)), f90(std::min(50. * green, 1.)) {}

  // All the light that part's shine sends back.
  [[nodiscard]] double Shine(const Shares& shares) const {
    return ((f0 * (shares.whole - shares.rise)) + (f90 * shares.rise)) * (1. + (f0 * ((1. / std::max(shares.whole, 1e-3)) - 1.)));
  }
  // Of the matte light from the front, over Lambert's.
  [[nodiscard]] double Front(double view_cosine, double light_cosine) const {
    return (1. - Shine(lobe->At(view_cosine))) * (1. - Shine(lobe->At(light_cosine))) / (1. - Shine(lobe->Mean()));
  }
  // Of a light of 1 all round the front, and of one from behind.
  [[nodiscard]] double FrontWhole(double view_cosine) const { return 1. - Shine(lobe->At(view_cosine)); }
  [[nodiscard]] double Behind(double view_cosine) const { return 1. - (f0 + ((f90 - f0) * std::pow(1. - view_cosine, 5.))); }
  // The game's matte colour lacks the part's F0 already.
  [[nodiscard]] double GameColour() const { return 1. / (1. - f0); }
};

// The share of metal of a surface whose matte colour has `matte` and whose F0 has `f0` as brightness: a base colour b with
// matte = 0.96 b (1 - share) and f0 = 0.04 (1 - share) + b share, found by halving; the last answer is kept (a sum asks it for every
// direction). Under 0.04 none.
inline double MetalOf(double matte, double f0) {
  if (f0 < 0.04) return 0.;
  thread_local std::array<double, 3> last = {-1., -1., 0.};
  if (last[0] == matte && last[1] == f0) return last[2];
  double low = 0.;
  double high = 1.;
  for (int halving = 0; halving < 60; ++halving) {
    const double share = (low + high) / 2.;
    const double base = (f0 - (0.04 * (1. - share))) / share;
    ((0.96 * base * (1. - share) > matte) ? low : high) = share;
  }
  last = {matte, f0, (low + high) / 2.};
  return last[2];
}

// The shine's Fresnel x its many bounces, each part's by its own F0. `single`: SharesAt(view).whole.
template <size_t COUNT>
std::array<double, COUNT> Fresnel(const std::array<double, COUNT>& f0, double green, double metal, double single, double cosine) {
  const double f90 = std::min(50. * green, 1.);
  const double rise = std::pow(1. - cosine, 5.);
  const double lost = (1. / single) - 1.;
  const auto part = [&](double own) { return (own + ((f90 - own) * rise)) * (1. + (own * lost)); };
  std::array<double, COUNT> sent;
  for (size_t channel = 0; channel < COUNT; ++channel) {
    if (metal <= 0.) {
      sent[channel] = part(f0[channel]);
    } else {
      const double base = std::clamp((f0[channel] - (0.04 * (1. - metal))) / metal, 0., 1.);
      sent[channel] = ((1. - metal) * part(0.04)) + (metal * part(base));
    }
  }
  return sent;
}

}  // namespace tw_lobe
