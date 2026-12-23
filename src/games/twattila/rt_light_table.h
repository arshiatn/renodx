/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The place table (R-802 step W): which torches the helper's list holds, for the game's light shaders, whose draws carry no
// index into it. Made by rt_light_table.hpp, read by rt_local_lights.hlsli at t60 (a raw buffer). The same text is HLSL and
// C++. [OURS: NVIDIA's lights carry their index into every pass (rt_light_match.h); the game's do not.]
//
// Four words: the byte the torches start at, their number, 0, 0. Then RT_LIGHT_TABLE_BUCKETS words, a bucket's first entry
// and its number of entries (shift RT_LIGHT_TABLE_COUNT_SHIFT). Then the entries, a torch's number each. Then the torches,
// place and reach each. A torch stands in every cell of one metre that the cube of RT_LIGHT_MATCH_DISTANCE round it touches,
// so a light within that distance of it finds it in its own cell's bucket alone (cells share buckets: compare the place).
#ifndef SRC_GAMES_TWATTILA_RT_LIGHT_TABLE_H_
#define SRC_GAMES_TWATTILA_RT_LIGHT_TABLE_H_

static const unsigned int RT_LIGHT_TABLE_HEADER_BYTES = 16u;
static const unsigned int RT_LIGHT_TABLE_BUCKETS = 65536u;
static const unsigned int RT_LIGHT_TABLE_COUNT_SHIFT = 18u;
static const unsigned int RT_LIGHT_TABLE_FIRST_MASK = 262143u;
static const unsigned int RT_LIGHT_TABLE_COUNT_MAX = 16383u;

// What the helper writes into the light mask at texel (0, b9's tile row) of a frame whose picker chose from the whole list:
// there no tile has a list of its own (rt_local_lights.hlsli). In a frame with tile lists that texel holds four torch numbers
// (0 to 127, 255 none), never 254.
static const unsigned int RT_LIGHT_LIST_MARKER = 0xFEFEFEFEu;

// The bucket of the cell floor(position) (its coordinates as two's complement).
inline unsigned int RtLightTableBucket(unsigned int x, unsigned int y, unsigned int z) {
  unsigned int hash = (x * 0x9E3779B1u) ^ (y * 0x85EBCA77u) ^ (z * 0xC2B2AE3Du);
  hash ^= hash >> 15;
  return ((hash * 0x2C1B3C6Du) >> 7) & (RT_LIGHT_TABLE_BUCKETS - 1u);
}

#endif  // SRC_GAMES_TWATTILA_RT_LIGHT_TABLE_H_
