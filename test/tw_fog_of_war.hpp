/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The campaign's fog of war for tests: rt_material_hits.hlsli's hit_ground, whose world begins 25 km beside the scene and is 10,000 km wide, so that
// its edge leaves one share everywhere there. No map: all in sight.
#ifndef TEST_TW_FOG_OF_WAR_HPP_
#define TEST_TW_FOG_OF_WAR_HPP_

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <vector>

#include "../src/games/twattila/rt_material_forms.h"

namespace tw_fog_of_war {

constexpr double FIRST = 25'000.;
constexpr double WIDE = 1.0e7;

inline std::vector<std::array<uint32_t, 4>> Ground() {
  constexpr size_t SHROUD = GROUND_CONSTANTS + GROUND_CONSTANTS_CAMERA + GROUND_CONSTANTS_WEATHER + GROUND_CONSTANTS_HEIGHT + GROUND_CONSTANTS_SURFACE + GROUND_CONSTANTS_ARRAY
                            + GROUND_CONSTANTS_MAPPING + GROUND_CONSTANTS_GLOBAL;
  std::vector<std::array<uint32_t, 4>> rows(SHROUD + GROUND_CONSTANTS_SHROUD);
  const auto word = [](double value) { return std::bit_cast<uint32_t>(static_cast<float>(value)); };
  rows[GROUND_FRAME][0] = 1;
  rows[SHROUD][0] = word(1.);
  rows[SHROUD + 1] = {word(FIRST), word(-WIDE / 2.), word(FIRST + WIDE), word(WIDE / 2.)};
  return rows;
}

// What it leaves of a white light, by the game's own law (rt_shroud.hlsli) written again.
inline double Left() {
  const auto smooth = [](double value) {
    const double t = std::clamp(value, 0., 1.);
    return t * t * (3. - (2. * t));
  };
  const double seen = smooth(((-FIRST / WIDE) + 0.01) * 100.);
  const double dark = 0.2 * smooth((seen - 0.1) * 2.5);
  return dark + ((1. - dark) * smooth((seen - 0.5) * 2.));
}

}  // namespace tw_fog_of_war

#endif  // TEST_TW_FOG_OF_WAR_HPP_
