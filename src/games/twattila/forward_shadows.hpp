/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The forward-drawn shaders of Attila (64-bit) that take the rays' sun shadow under Ray-Traced Shadows Only, where the
// game's shadow map is empty (R-2041): which, where in each shader (screen_space_shadows::Patch), and their draws' binds.

#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include "./forward_census_rows.h"
#include "./rt_scene.hpp"
#include "./screen_space_shadows.hpp"

namespace twattila::forward_shadows {

// The battle's plane and river (Water Quality Ultra), at the shadow's end: t49 there is still the bed's, whose shadow lies
// elsewhere on the water, so the glitter alone takes it.
constexpr std::array<uint32_t, 2> BATTLE_WATER = {0xC9FBACCB, 0x2E9F5935};

// The campaign map's sea in all its builds, the whole of the sun's light at once (one visibility on the whole light sample:
// RTXPT PathTracerNEE.hlsli, Remix integrator_direct.slangh). t49 is the sea's own: rt_positions lifts the campaign's pixels
// under the sea's height up onto it. First the shadow map's readers, then the shadows-off build, then Water Quality Low's
// (no shadow map in any build).
constexpr std::array<uint32_t, 9> CAMPAIGN_SEA = {
    0x05A111E1, 0x82C6EE8B, 0x875E02F2, 0xA8168F0C, 0xF16834C6,  //
    0xE928D4B8,                                                  //
    0x370647E9, 0x450F6992, 0xA140EFBA};

// The census's other sun-lit rows are neither patched nor hooked, the light stays the game's:
// - units, buildings, leaves: the rays start behind them, not on their own surface (R-2409 part B);
// - the battle's other 28 waters: as BATTLE_WATER, and nothing binds them yet (R-2409 A5);
// - the campaign's 3 rivers (179AFACB, 1B25BD46, 8A7CEE80): painted into a map overlay, whose pixels are not the view's;
// - the campaign's lake (197D701E): nothing shows that it lies at the sea's height, so t49 may be its bed's.
static_assert(
    [] {
      const auto known = [](uint32_t hash) {
        const auto row = std::ranges::find(forward_census::FORWARD_ROWS, hash, &forward_census::ForwardRow::hash);
        return row != forward_census::FORWARD_ROWS.end() && row->family == forward_census::ForwardFamily::WATER
               && std::ranges::count(BATTLE_WATER, hash) + std::ranges::count(CAMPAIGN_SEA, hash) == 1;
      };
      return std::ranges::all_of(BATTLE_WATER, known) && std::ranges::all_of(CAMPAIGN_SEA, known);
    }(),
    "each hash is one water row of the census, none twice");

// After screen_space_shadows::Install and rt_scene::Install. Test only: RENODX_TW_FORWARD_SHADOWS=0 the four shaders and
// the form of before R-2041 step 5 (the A/B's other arm); =all every sun-lit row of the census too (t49 is the surface
// behind a unit then).
inline void Install() {
  std::array<char, 8> value = {};
  const DWORD length = GetEnvironmentVariableA("RENODX_TW_FORWARD_SHADOWS", value.data(), static_cast<DWORD>(value.size()));
  const std::string_view arm(value.data(), (length < value.size()) ? length : 0);
  if (arm == "0") {
    screen_space_shadows::PatchForwardShadows(rt_scene::FORWARD_SHADOW_READERS, true, true);
    rt_scene::InstallShadowReaders(rt_scene::FORWARD_SHADOW_READERS, true);
    return;
  }
  screen_space_shadows::PatchForwardShadows(BATTLE_WATER, true, true);
  screen_space_shadows::PatchForwardShadows(CAMPAIGN_SEA, true, true, true);
  rt_scene::InstallShadowReaders(BATTLE_WATER, true);
  rt_scene::InstallShadowReaders(CAMPAIGN_SEA, true);
  if (arm != "all") return;
  std::vector<uint32_t> at_shadows_end;
  std::vector<uint32_t> whole_light;
  for (const auto& row : forward_census::FORWARD_ROWS) {
    if (row.kind == forward_census::ForwardKind::NOT_SUN_LIT
        || std::ranges::count(BATTLE_WATER, row.hash) + std::ranges::count(CAMPAIGN_SEA, row.hash) != 0) {
      continue;
    }
    if (row.kind == forward_census::ForwardKind::READER && row.family != forward_census::ForwardFamily::WATER) {
      at_shadows_end.push_back(row.hash);
    } else {
      whole_light.push_back(row.hash);
    }
  }
  screen_space_shadows::PatchForwardShadows(at_shadows_end, true, true);
  screen_space_shadows::PatchForwardShadows(whole_light, true, true, true);
  rt_scene::InstallShadowReaders(at_shadows_end, true);
  rt_scene::InstallShadowReaders(whole_light, true);
}

}  // namespace twattila::forward_shadows
