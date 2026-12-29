/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The game's battle fog on a light path, written again in doubles for the tests of the haze (src/games/twattila/rt_battle_fog.hlsli has the
// helper's), and five sets of its numbers.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace tw_haze {

using Fog = std::array<std::array<float, 4>, 3>;  // the sun texture's texels 10 to 12
using Place = std::array<double, 3>;              // on the map: the curve reads heights
inline constexpr size_t FOG_TEXEL = 10;           // rt_battle_fog.hlsli BATTLE_FOG_TEXEL
inline constexpr float FOG_MARK = 2.f;            // and its mark

// A later part of a path leaves exactly 1/2 and adds 1.5, however long; the first part leaves all (but for a level way under a millimetre).
inline constexpr Fog HALF = {{{3.f, 3.f, 3.f, 1e30f}, {0.5f, 0.f, 0.f, 0.f}, {1000.f, 0.f, 1.f, FOG_MARK}}};
// The curve bends with the way, the level way and the height of the way's end.
inline constexpr Fog MISTY = {{{3.f, 3.f, 3.f, 8.f}, {0.3f, 1.f / 12.f, 0.f, 0.7f}, {0.5f, 0.f, 1.f, FOG_MARK}}};
// The same without its height part, which is thickest at the ground: a way up from there leaves less than all.
inline constexpr Fog MISTY_LEVEL = {{{3.f, 3.f, 3.f, 8.f}, {0.f, 1.f / 12.f, 0.f, 0.7f}, {0.5f, 0.f, 1.f, FOG_MARK}}};
// The same without an upper end of the fog: from high above, too, the way behind the surface takes light.
inline constexpr Fog MISTY_HIGH = {{{3.f, 3.f, 3.f, 1e30f}, {0.3f, 1.f / 12.f, 0.f, 0.7f}, {0.5f, 0.f, 1.f, FOG_MARK}}};

// Nothing within 4 km; at the far plane, where the game's fog finds the sky, half of the light is left and 1.5 comes on top.
inline constexpr Fog FAR_SKY = {{{3.f, 3.f, 3.f, 1e30f}, {0.f, 0.001f, -4.f, 0.5f}, {1.f, 0.f, 1.f, FOG_MARK}}};
inline constexpr double SKY_WAY = 13000.;  // metres to it (rt_battle_fog.hlsli SKY_FOG_DISTANCE)

// battlefog00's amount of fog before its clear distance; its colour's blend toward the sky follows it.
inline double Amount(const Fog& fog, double way, double end_height) {
  const auto& [a, b, c] = fog;
  const double low = std::clamp((double{a[3]} - end_height) / a[3], 0., 1.);
  return (b[0] * low * low * (3. - (2. * low))) + std::clamp(b[3] - (b[3] / std::exp2(1.44269502 * ((way * b[1]) + b[2]))), 0., 1.);
}

// battlefog00's opacity at Fog Strength 1.
inline double Opacity(const Fog& fog, double way, double across, double end_height) {
  const double clear = std::min(across * fog[2][0], 1.);
  return std::clamp(clear * clear * (3. - (2. * clear)) * Amount(fog, way, end_height), 0., 1.);
}

// What reaches `start` of a light of `light` at `hit`: dimmed, and the haze's own with it (its colour without the sky's: c.y 0). `eye`: the
// camera, which sees `start`.
inline double Arriving(const Fog& fog, const Place& eye, const Place& start, const Place& hit, double light) {
  const double before = std::hypot(start[0] - eye[0], start[1] - eye[1], start[2] - eye[2]);
  const double before_across = std::hypot(start[0] - eye[0], start[2] - eye[2]);
  const double leg = std::hypot(hit[0] - start[0], hit[1] - start[1], hit[2] - start[2]);
  const double leg_across = std::hypot(hit[0] - start[0], hit[2] - start[2]);
  const double left = std::min((1. - Opacity(fog, before + leg, before_across + leg_across, hit[1])) / std::max(1. - Opacity(fog, before, before_across, start[1]), 1. / 1024.), 1.);
  return (light * left) + (fog[0][0] * (1. - left));
}

// What reaches `start` of the light `whole` that arrives there without the smoke, haze and all, when a card of light `card_light` `metres` down the way
// covers `covers` of what lies behind it: the card's light through the haze before it, and `whole`, each by its share.
inline double ArrivingPastCard(const Fog& fog, const Place& eye, const Place& start, const Place& direction, double metres, double covers, double whole, double card_light = 0.) {
  const Place card = {start[0] + (direction[0] * metres), start[1] + (direction[1] * metres), start[2] + (direction[2] * metres)};
  return (covers * Arriving(fog, eye, start, card, card_light)) + ((1. - covers) * whole);
}

// The same as Arriving, the mean over a matte surface's directions, under or over a level plane at `height` that sends `light` everywhere.
inline double ArrivingFromPlane(const Fog& fog, const Place& eye, const Place& start, double height, double light) {
  constexpr int STEPS = 1000;
  double sum = 0.;
  for (int step = 0; step < STEPS; ++step) {
    const double cosine = std::sqrt((step + 0.5) / STEPS);
    const double across = std::abs(height - start[1]) * std::sqrt(1. - (cosine * cosine)) / cosine;
    sum += Arriving(fog, eye, start, {start[0] + across, height, start[2]}, light);
  }
  return sum / STEPS;
}

}  // namespace tw_haze
