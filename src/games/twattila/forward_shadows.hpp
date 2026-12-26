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
#include <mutex>
#include <span>
#include <string>
#include <vector>

#include "./forward_census_rows.h"
#include "./rt_scene.hpp"
#include "./screen_space_shadows.hpp"

namespace twattila::forward_shadows {

// The battle's plane and river (Water Quality Ultra), at the shadow's end: t49 there is still the bed's, whose shadow lies
// elsewhere on the water, so here the glitter alone takes it; late_light.hpp gives them their own shadow, on the whole light.
constexpr std::array<uint32_t, 2> BATTLE_WATER = {0xC9FBACCB, 0x2E9F5935};

// The battle's waters that late_light.hpp alone gives a shadow: the game keeps its own bytes, no draw of theirs binds t49, and only the
// draw in full shadow reads it. Without a shadow map of their own the placed water meshes, also the plane below Water Quality Ultra
// and with the game's shadows off (2E69BF8E), and the river with them off, in Shader Model 4.1 and 4.0. Then the sea: Water Quality
// High and Ultra (2BD86A89, whose shadow map is empty under Shadows Only), Medium, Low, and with the game's shadows off its two; Medium's
// and Low's Shader Model 4.1 builds (BEFDC3F9, 333ECE21: the same instructions; the game's setting gfx_shadermodel 2 binds them).
constexpr std::array<uint32_t, 10> LATE_WATER = {0x2E69BF8E, 0x52228234, 0x5CB9A865, 0x2BD86A89, 0x108F6C71,
                                                 0x301DB1B5, 0x6583F5D8, 0x33758F15, 0xBEFDC3F9, 0x333ECE21};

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
// - the battle's other 18 waters: the open sea's three surfaces (R-2722: nothing binds them) and the builds with a shadow map of their own
//   that the game's setting gfx_shadermodel 1 and 2 binds (R-3127, open);
// - the campaign's 3 rivers (179AFACB, 1B25BD46, 8A7CEE80): painted into a map overlay, whose pixels are not the view's;
// - the campaign's lake (197D701E): nothing shows that it lies at the sea's height, so t49 may be its bed's.
static_assert(
    [] {
      const auto known = [](uint32_t hash) {
        const auto row = std::ranges::find(forward_census::FORWARD_ROWS, hash, &forward_census::ForwardRow::hash);
        return row != forward_census::FORWARD_ROWS.end() && row->family == forward_census::ForwardFamily::WATER
               && std::ranges::count(BATTLE_WATER, hash) + std::ranges::count(LATE_WATER, hash) + std::ranges::count(CAMPAIGN_SEA, hash) == 1;
      };
      return std::ranges::all_of(BATTLE_WATER, known) && std::ranges::all_of(LATE_WATER, known) && std::ranges::all_of(CAMPAIGN_SEA, known);
    }(),
    "each hash is one water row of the census, none twice");

// The rows whose reads of the sun's colour do not all take the whole light once: each read's rule in code order (the fog's
// too, unused), from the judged table of every read against the game's own shadowed build of the shader (R-2041;
// test/tw_forward_shadows C4 holds them to it).
// - `nvidia`, what ships: one visibility on the whole of the sun's light (RTXPT PathTracerNEE.hlsli, Remix
//   integrator_direct.slangh). The battle sea reads the sun's colour once more as a mere brightness, for the picture of the
//   orders on the water: no light, so it stays the game's own, without the shadow and without the sails' colour (t50)
//   [OURS OP-347: NVIDIA shows an interface in the world unlit (dxvk-remix rtx_instance_manager.cpp:1275-1279); only its
//   brightness by the sun's colour is the game's].
// - `game`, the test arm (Install): the strengths of the game's shadowed build; a water that has none takes its family's. The
//   open sea's three surfaces (2D1628C2, 3E246D7F, 878D129C): the floor .15 is the battle sea's (2BD86A89) [OURS: no shadowed
//   build of them exists to read it from].
// Empty: every read once, or in the game's form a shader with a shadow map of its own, which takes it at that shadow's end.
struct ReadRule {
  std::span<const uint32_t> hashes = {};
  std::span<const screen_space_shadows::SunRead> nvidia = {};
  std::span<const screen_space_shadows::SunRead> game = {};
};

constexpr screen_space_shadows::SunRead NO_LIGHT = {uint8_t{0}, 1.f};
constexpr screen_space_shadows::SunRead BARE = {uint8_t{0}, 0.f};
constexpr screen_space_shadows::SunRead ONCE = {uint8_t{1}, 0.f};
constexpr screen_space_shadows::SunRead SQUARED = {uint8_t{2}, 0.f};

constexpr std::array<screen_space_shadows::SunRead, 5> ORDER_OVERLAY_BARE = {ONCE, ONCE, ONCE, ONCE, NO_LIGHT};
// The campaign's shaders have its first three reads.
constexpr std::array<screen_space_shadows::SunRead, 5> SEA_STRENGTHS = {{{uint8_t{1}, 0.15f}, ONCE, ONCE, {uint8_t{1}, 0.2f}, NO_LIGHT}};
// Last the fog's read, which some builds do not have.
constexpr std::array<screen_space_shadows::SunRead, 4> RIVER_STRENGTHS = {BARE, ONCE, ONCE, BARE};
constexpr std::array<screen_space_shadows::SunRead, 5> SKIN_STRENGTHS = {ONCE, SQUARED, SQUARED, ONCE, BARE};

// The battle sea with a shadow map of its own, and without.
constexpr std::array<uint32_t, 5> ORDER_OVERLAY_READERS = {0x2BD86A89, 0x18FF7787, 0x1F407A91, 0x2BD79C89, 0xE31E1F10};
constexpr std::array<uint32_t, 6> ORDER_OVERLAY_SEAS = {0x108F6C71, 0x301DB1B5, 0x333ECE21, 0x33758F15, 0x6583F5D8, 0xBEFDC3F9};
// The campaign's sea and lake, and the open sea's three surfaces.
constexpr std::array<uint32_t, 8> THREE_READ_SEAS = {0x370647E9, 0x450F6992, 0xA140EFBA, 0xE928D4B8, 0x197D701E, 0x2D1628C2, 0x3E246D7F, 0x878D129C};
constexpr std::array<uint32_t, 1> RIVERS = {0x2E69BF8E};
constexpr std::array<uint32_t, 2> RIVERS_WITH_FOG = {0x52228234, 0x5CB9A865};
// The skins' builds with the game's shadows off: HDR on, and off (with the fog's read).
constexpr std::array<uint32_t, 40> SKINS = {
    0x010F0588, 0x02823A6E, 0x05395676, 0x05F8882A, 0x0ABBEBC5, 0x0DE57A60, 0x2541A9AE, 0x2595D6C1, 0x2AB48C46, 0x2FF2DC31,
    0x37179ACC, 0x3F22A298, 0x4EA8F524, 0x8202479F, 0x8334764E, 0x8358A8FB, 0x95A61EE5, 0x980ED07B, 0xA50D7796, 0xA6E411FB,
    0xA9139837, 0xB08B8CDE, 0xB28C0298, 0xB350FF21, 0xB4EA4098, 0xBA3A0227, 0xBD287FA1, 0xC4D06E2E, 0xC5129126, 0xC52DCFE0,
    0xC6B7ED30, 0xCE808BF4, 0xD3233D11, 0xD99AB539, 0xF6292154, 0xF6827AE6, 0xF83CC0B2, 0xF9A03362, 0xFAAC7853, 0xFC218B94};
constexpr std::array<uint32_t, 40> SKINS_WITH_FOG = {
    0x05DE09B6, 0x1201C20C, 0x13F1646D, 0x23C23400, 0x2BA61CAE, 0x34360E05, 0x36E99571, 0x38C06C7C, 0x47DC8B5F, 0x4A1C69EB,
    0x4E7CBA92, 0x4FBA1780, 0x53D8A95D, 0x5C4C6AB1, 0x66946AAA, 0x7284C2BA, 0x7E3D25F9, 0x80329B9C, 0x819571AB, 0x8618B70D,
    0x8D2B2BBA, 0x8F9F97D4, 0x96AD36AA, 0xA38A97C7, 0xA4742966, 0xAD21104F, 0xB20C4976, 0xB97B582B, 0xB97B6C68, 0xBAFFD3FF,
    0xC7B98810, 0xC86BEF28, 0xCE961FCE, 0xD539CE88, 0xE6DD2E10, 0xE946AEC3, 0xF5F5D0B2, 0xF77B6B6F, 0xF8ECD867, 0xFEDC461E};

// The deferred skins without a shadow of their own (light_bounce::SunDraw::shadowless): the game's form takes the shadow twice on
// their translucency lobe, as the other 20 deferred skins take the game's (DF104626).
constexpr std::array<uint32_t, 4> SHADOWLESS_SUN_SKINS = {0x592DA747, 0xD40229F1, 0x0969A752, 0xB8693711};

constexpr std::array<ReadRule, 7> READ_RULES = {{
    {.hashes = ORDER_OVERLAY_READERS, .nvidia = ORDER_OVERLAY_BARE},
    {.hashes = ORDER_OVERLAY_SEAS, .nvidia = ORDER_OVERLAY_BARE, .game = SEA_STRENGTHS},
    {.hashes = THREE_READ_SEAS, .game = std::span(SEA_STRENGTHS).first(3)},
    {.hashes = RIVERS, .game = std::span(RIVER_STRENGTHS).first(3)},
    {.hashes = RIVERS_WITH_FOG, .game = RIVER_STRENGTHS},
    {.hashes = SKINS, .game = std::span(SKIN_STRENGTHS).first(4)},
    {.hashes = SKINS_WITH_FOG, .game = SKIN_STRENGTHS},
}};
static_assert(
    std::ranges::all_of(READ_RULES,
                        [](const ReadRule& rule) {
                          return std::ranges::all_of(rule.hashes, [&rule](uint32_t hash) {
                            const auto row = std::ranges::lower_bound(forward_census::FORWARD_ROWS, hash, {}, &forward_census::ForwardRow::hash);
                            const auto rules = std::ranges::count_if(READ_RULES, [hash](const ReadRule& other) { return std::ranges::count(other.hashes, hash) != 0; });
                            return rules == 1 && row != forward_census::FORWARD_ROWS.end() && row->hash == hash
                                   && row->kind != forward_census::ForwardKind::NOT_SUN_LIT
                                   && (rule.game.empty() || row->kind != forward_census::ForwardKind::READER);
                          });
                        }),
    "each hash is one sun-lit row of the census under one rule, the game's strengths where no shadow map is read");

// After screen_space_shadows::Install and rt_scene::Install. Test only:
// - RENODX_TW_FORWARD_SHADOWS=0: the four shaders and the form of before R-2041 step 5 (the A/B's other arm). Not wholly the
//   build of before: the add-on lifts the campaign's pixels onto the sea in all its nine builds in this arm too.
//   =all: every sun-lit row of the census too (t49 is the surface behind a unit then).
// - RENODX_TW_FORWARD_SHADOW_FORM=game: the game's own strengths (READ_RULES; at the shadow's end where a shader reads the
//   shadow map) in place of NVIDIA's one visibility, on the rows the first switch binds, and on the 24 deferred skins
//   (SunDraw::whole_light and SHADOWLESS_SUN_SKINS); not with its 0.
inline void Install() {
  const auto variable = [](const char* name) {
    std::array<char, 8> value = {};
    const DWORD length = GetEnvironmentVariableA(name, value.data(), static_cast<DWORD>(value.size()));
    return std::string(value.data(), (length < value.size()) ? length : 0);
  };
  const std::string arm = variable("RENODX_TW_FORWARD_SHADOWS");
  const bool game_form = variable("RENODX_TW_FORWARD_SHADOW_FORM") == "game";
  if (arm == "0") {
    screen_space_shadows::PatchForwardShadows(rt_scene::FORWARD_SHADOW_READERS, true, true);
    rt_scene::InstallShadowReaders(rt_scene::FORWARD_SHADOW_READERS, true);
    return;
  }
  for (const auto& rule : READ_RULES) {
    if (const auto& reads = (game_form ? rule.game : rule.nvidia); !reads.empty()) {
      screen_space_shadows::SetForwardSunReads(rule.hashes, reads);
    }
  }
  if (game_form) {
    screen_space_shadows::PatchSunAsGame(SHADOWLESS_SUN_SKINS);
  } else {
    screen_space_shadows::PatchForwardShadows(BATTLE_WATER, true, true);
    screen_space_shadows::KeepWholeLight(BATTLE_WATER);
    screen_space_shadows::KeepWholeLight(LATE_WATER);
    {
      // The sea takes late_light.hpp's shadow: none of the readers the log names as lit everywhere (rt_scene.hpp NoteShadowReader).
      const std::unique_lock lock(rt_scene::internal::runtime.mutex);
      rt_scene::internal::runtime.reader_shaders.insert(LATE_WATER.begin(), LATE_WATER.end());
    }
    screen_space_shadows::PatchForwardShadows(CAMPAIGN_SEA, true, true, true);
    rt_scene::InstallShadowReaders(BATTLE_WATER, true);
    rt_scene::InstallShadowReaders(CAMPAIGN_SEA, true);
    if (arm != "all") return;
  }
  std::vector<uint32_t> at_shadows_end;
  std::vector<uint32_t> whole_light;
  for (const auto& row : forward_census::FORWARD_ROWS) {
    const bool bound = std::ranges::count(BATTLE_WATER, row.hash) + std::ranges::count(CAMPAIGN_SEA, row.hash) != 0;
    if (row.kind == forward_census::ForwardKind::NOT_SUN_LIT || (bound ? !game_form : arm != "all")) continue;
    if (row.kind == forward_census::ForwardKind::READER && (game_form || row.family != forward_census::ForwardFamily::WATER)) {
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
