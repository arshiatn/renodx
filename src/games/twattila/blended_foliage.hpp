/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

// Attila's Alpha Blend: leaves and grass near the camera are drawn into lists of blended pixels behind the light, not into the G-buffer. Their
// pixel shaders, the game's and The Dawnless Days' (the shader census' OIT_FOLIAGE rows, forward_census_rows.h: addon.cpp checks that they are
// the same ones), each with a G-buffer pixel shader of such a plant: its textures and constants have the same names, so its rows in the
// materials' tables are the blended one's too (rt_material.hpp).
namespace twattila::blended_foliage {

struct Blended {
  uint32_t hash = 0;
  uint32_t solid = 0;
};

// In rising order of the hashes.
constexpr std::array<Blended, 40> SHADERS = {{
    {.hash = 0x0C375991, .solid = 0x23A8968D},
    {.hash = 0x0F7F49E2, .solid = 0x39F985CD},
    {.hash = 0x10109427, .solid = 0x23A8968D},
    {.hash = 0x10FB512C, .solid = 0x39F985CD},
    {.hash = 0x153497D2, .solid = 0x23A8968D},
    {.hash = 0x1A58532C, .solid = 0x613FCA73},
    {.hash = 0x1BDE4E9D, .solid = 0x39F985CD},
    {.hash = 0x1D1E0D36, .solid = 0xC220BF1E},
    {.hash = 0x1D40887D, .solid = 0x613FCA73},
    {.hash = 0x2596ECA6, .solid = 0x613FCA73},
    {.hash = 0x305C940C, .solid = 0x23A8968D},
    {.hash = 0x32E0182A, .solid = 0x23A8968D},
    {.hash = 0x348F6F8C, .solid = 0x23A8968D},
    {.hash = 0x50138B9D, .solid = 0x23A8968D},
    {.hash = 0x50F6A618, .solid = 0x39F985CD},
    {.hash = 0x5ADA3882, .solid = 0x39F985CD},
    {.hash = 0x6613EF33, .solid = 0xC220BF1E},
    {.hash = 0x6FB93650, .solid = 0xC220BF1E},
    {.hash = 0x7424F3B4, .solid = 0x613FCA73},
    {.hash = 0x88CBA801, .solid = 0x39F985CD},
    {.hash = 0x88D39D8E, .solid = 0x39F985CD},
    {.hash = 0x89A78CBE, .solid = 0x23A8968D},
    {.hash = 0x8CE99E1F, .solid = 0x39F985CD},
    {.hash = 0x90F09B46, .solid = 0x613FCA73},
    {.hash = 0x99808ED0, .solid = 0x23A8968D},
    {.hash = 0x9FA74069, .solid = 0x39F985CD},
    {.hash = 0x9FA7EA5B, .solid = 0x613FCA73},
    {.hash = 0xA9D4C464, .solid = 0xC220BF1E},
    {.hash = 0xAFEC4D43, .solid = 0x613FCA73},
    {.hash = 0xB175AB0D, .solid = 0xC220BF1E},
    {.hash = 0xB909B1D4, .solid = 0xC220BF1E},
    {.hash = 0xBCBE6593, .solid = 0x613FCA73},
    {.hash = 0xCB9000BF, .solid = 0xC220BF1E},
    {.hash = 0xDF9A1ED8, .solid = 0xC220BF1E},
    {.hash = 0xE9DC40F9, .solid = 0x613FCA73},
    {.hash = 0xEDA4C008, .solid = 0xC220BF1E},
    {.hash = 0xEF411ECA, .solid = 0xC220BF1E},
    {.hash = 0xF054007C, .solid = 0x613FCA73},
    {.hash = 0xF2C2DE70, .solid = 0x39F985CD},
    {.hash = 0xF411ABD8, .solid = 0x23A8968D},
}};
static_assert(std::ranges::is_sorted(SHADERS, {}, &Blended::hash));

// Alone, for SceneShader::blended_pixel_shaders.
constexpr auto HASHES = [] {
  std::array<uint32_t, SHADERS.size()> hashes = {};
  std::ranges::transform(SHADERS, hashes.begin(), &Blended::hash);
  return hashes;
}();

// The G-buffer pixel shader that stands for `pixel_shader`: itself, if it isn't blended.
constexpr uint32_t SolidOf(uint32_t pixel_shader) {
  const auto blended = std::ranges::lower_bound(SHADERS, pixel_shader, {}, &Blended::hash);
  return (blended != SHADERS.end() && blended->hash == pixel_shader) ? blended->solid : pixel_shader;
}

}  // namespace twattila::blended_foliage
