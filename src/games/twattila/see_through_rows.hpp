/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Where the pixel shaders of the blended leaves and grass (blended_foliage.hpp) have what see_through_leaf.ps_5_0.hlsl and see_through_grass.ps_5_0.hlsl
// read: the colour is at t0, the burnt picture at t1 and the noise at t3 in all of them, their samplers are not.

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

#include "./blended_foliage.hpp"

namespace twattila::see_through {

struct Row {
  uint32_t hash = 0;
  bool grass = false;
  uint32_t colour_sampler = 0;
  uint32_t burnt_sampler = 0;  // grass's
  uint32_t noise_sampler = 0;
  uint32_t range_buffer = 0;  // the constant buffer with the distance (c4.x) nearer than which The Dawnless Days' leaves are dropped; 0: none
};

constexpr std::array<Row, 40> ROWS = {{
    {.hash = 0x0C375991, .grass = true, .colour_sampler = 3, .burnt_sampler = 11, .noise_sampler = 4},
    {.hash = 0x0F7F49E2, .grass = true, .colour_sampler = 3, .burnt_sampler = 12, .noise_sampler = 4},
    {.hash = 0x10109427, .grass = true, .colour_sampler = 4, .burnt_sampler = 12, .noise_sampler = 5},
    {.hash = 0x10FB512C, .grass = true, .colour_sampler = 3, .burnt_sampler = 12, .noise_sampler = 4},
    {.hash = 0x153497D2, .grass = true, .colour_sampler = 4, .burnt_sampler = 12, .noise_sampler = 5},
    {.hash = 0x1A58532C, .colour_sampler = 4, .noise_sampler = 9, .range_buffer = 5},
    {.hash = 0x1BDE4E9D, .grass = true, .colour_sampler = 3, .burnt_sampler = 12, .noise_sampler = 4},
    {.hash = 0x1D1E0D36, .colour_sampler = 3, .noise_sampler = 8},
    {.hash = 0x1D40887D, .colour_sampler = 4, .noise_sampler = 9, .range_buffer = 5},
    {.hash = 0x2596ECA6, .colour_sampler = 4, .noise_sampler = 9, .range_buffer = 5},
    {.hash = 0x305C940C, .grass = true, .colour_sampler = 4, .burnt_sampler = 12, .noise_sampler = 5},
    {.hash = 0x32E0182A, .grass = true, .colour_sampler = 4, .burnt_sampler = 12, .noise_sampler = 5},
    {.hash = 0x348F6F8C, .grass = true, .colour_sampler = 4, .burnt_sampler = 12, .noise_sampler = 5},
    {.hash = 0x50138B9D, .grass = true, .colour_sampler = 4, .burnt_sampler = 12, .noise_sampler = 5},
    {.hash = 0x50F6A618, .grass = true, .colour_sampler = 2, .burnt_sampler = 11, .noise_sampler = 3},
    {.hash = 0x5ADA3882, .grass = true, .colour_sampler = 3, .burnt_sampler = 12, .noise_sampler = 4},
    {.hash = 0x6613EF33, .colour_sampler = 3, .noise_sampler = 8},
    {.hash = 0x6FB93650, .colour_sampler = 3, .noise_sampler = 8},
    {.hash = 0x7424F3B4, .colour_sampler = 4, .noise_sampler = 9, .range_buffer = 5},
    {.hash = 0x88CBA801, .grass = true, .colour_sampler = 3, .burnt_sampler = 12, .noise_sampler = 4},
    {.hash = 0x88D39D8E, .grass = true, .colour_sampler = 3, .burnt_sampler = 12, .noise_sampler = 4},
    {.hash = 0x89A78CBE, .grass = true, .colour_sampler = 4, .burnt_sampler = 12, .noise_sampler = 5},
    {.hash = 0x8CE99E1F, .grass = true, .colour_sampler = 3, .burnt_sampler = 12, .noise_sampler = 4},
    {.hash = 0x90F09B46, .colour_sampler = 4, .noise_sampler = 9, .range_buffer = 5},
    {.hash = 0x99808ED0, .grass = true, .colour_sampler = 3, .burnt_sampler = 11, .noise_sampler = 4},
    {.hash = 0x9FA74069, .grass = true, .colour_sampler = 2, .burnt_sampler = 11, .noise_sampler = 3},
    {.hash = 0x9FA7EA5B, .colour_sampler = 3, .noise_sampler = 8, .range_buffer = 4},
    {.hash = 0xA9D4C464, .colour_sampler = 2, .noise_sampler = 7},
    {.hash = 0xAFEC4D43, .colour_sampler = 3, .noise_sampler = 8, .range_buffer = 4},
    {.hash = 0xB175AB0D, .colour_sampler = 3, .noise_sampler = 8},
    {.hash = 0xB909B1D4, .colour_sampler = 2, .noise_sampler = 7},
    {.hash = 0xBCBE6593, .colour_sampler = 4, .noise_sampler = 9, .range_buffer = 5},
    {.hash = 0xCB9000BF, .colour_sampler = 3, .noise_sampler = 8},
    {.hash = 0xDF9A1ED8, .colour_sampler = 3, .noise_sampler = 8},
    {.hash = 0xE9DC40F9, .colour_sampler = 4, .noise_sampler = 9, .range_buffer = 5},
    {.hash = 0xEDA4C008, .colour_sampler = 3, .noise_sampler = 8},
    {.hash = 0xEF411ECA, .colour_sampler = 3, .noise_sampler = 8},
    {.hash = 0xF054007C, .colour_sampler = 4, .noise_sampler = 9, .range_buffer = 5},
    {.hash = 0xF2C2DE70, .grass = true, .colour_sampler = 3, .burnt_sampler = 12, .noise_sampler = 4},
    {.hash = 0xF411ABD8, .grass = true, .colour_sampler = 4, .burnt_sampler = 12, .noise_sampler = 5},
}};
static_assert(std::ranges::equal(ROWS, blended_foliage::HASHES, {}, &Row::hash));

}  // namespace twattila::see_through
