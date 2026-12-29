/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The place table (R-802 step W): which torches the helper's list holds, for the game's light shaders, whose draws carry no
// index into it. The graphics card makes it anew in every frame that asks (rt_light_table.cs_5_0.hlsl, rt_light_table.hpp),
// rt_local_lights.hlsli reads it at t60 (a raw buffer). The same text is HLSL and C++.
// [OURS OP-023: that there is a table: NVIDIA's lights carry their index into every pass (rt_light_match.h); the game's do not.]
// Hash cells filled by a counting sort [NV: vk_gltf_renderer ec55fd4 shaders/caustics_grid.slang, src/caustics.cpp:395-408],
// a torch in each of the at most 8 cells it touches [NV: GPU Gems 3 ch. 32, 32.1.2].
//
// Four words: the byte the torches start at, their number, 0, 0. Then RT_LIGHT_TABLE_BUCKETS words, a bucket's first entry
// and its number of entries (shift RT_LIGHT_TABLE_COUNT_SHIFT). Then the entries, a torch's number each. Then the torches,
// place and reach each. A torch stands in every cell of one metre that the cube of RT_LIGHT_MATCH_DISTANCE round it touches,
// so a light within that distance of it finds it in its own cell's bucket alone (cells share buckets: compare the place).
#ifndef SRC_GAMES_TWATTILA_RT_LIGHT_TABLE_H_
#define SRC_GAMES_TWATTILA_RT_LIGHT_TABLE_H_

// None of the sizes changes a picture: twice as many buckets as torches at most, a cell wider than a torch's cube, and a word
// that holds the first of 8 entries a torch beside a count of 14 bits (a bucket's entries past it are left out).
static const unsigned int RT_LIGHT_TABLE_TORCHES = 32768u;  // dlaa_bridge.h RT_LISTED_LIGHTS
static const unsigned int RT_LIGHT_TABLE_HEADER_BYTES = 16u;
static const unsigned int RT_LIGHT_TABLE_BUCKETS = 65536u;
static const unsigned int RT_LIGHT_TABLE_COUNT_SHIFT = 18u;
static const unsigned int RT_LIGHT_TABLE_FIRST_MASK = 262143u;
static const unsigned int RT_LIGHT_TABLE_COUNT_MAX = 16383u;
static const unsigned int RT_LIGHT_TABLE_ENTRIES_BYTE = RT_LIGHT_TABLE_HEADER_BYTES + (RT_LIGHT_TABLE_BUCKETS * 4u);
static const unsigned int RT_LIGHT_TABLE_TORCHES_BYTE = RT_LIGHT_TABLE_ENTRIES_BYTE + (RT_LIGHT_TABLE_TORCHES * 8u * 4u);
static const unsigned int RT_LIGHT_TABLE_BYTES = RT_LIGHT_TABLE_TORCHES_BYTE + (RT_LIGHT_TABLE_TORCHES * 16u);

// Its maker's: one torch of the list as the helper gets it (dlaa_bridge.h RtLight: place, reach, colour, kind), and the work buffer, a
// word a bucket and behind them one a block of buckets.
static const unsigned int RT_LIGHT_TABLE_LISTED_BYTES = 32u;
static const unsigned int RT_LIGHT_TABLE_BLOCK = 256u;
static const unsigned int RT_LIGHT_TABLE_WORK_BYTES = (RT_LIGHT_TABLE_BUCKETS + (RT_LIGHT_TABLE_BUCKETS / RT_LIGHT_TABLE_BLOCK)) * 4u;
static const unsigned int RT_LIGHT_TABLE_COUNT = 1u;    // a thread a torch
static const unsigned int RT_LIGHT_TABLE_BLOCKS = 2u;   // a thread a bucket
static const unsigned int RT_LIGHT_TABLE_SUMS = 3u;     // a thread a block
static const unsigned int RT_LIGHT_TABLE_ADD = 4u;      // a thread a bucket
static const unsigned int RT_LIGHT_TABLE_SCATTER = 5u;  // a thread a torch

// What the helper writes into the light mask at texel (0, b9's tile row) of a frame whose picker chose from the whole list:
// there no tile has a list of its own (rt_local_lights.hlsli). In a frame with tile lists that texel holds four torch numbers
// (0 to 127, 255 none), never 254.
static const unsigned int RT_LIGHT_LIST_MARKER = 0xFEFEFEFEu;

// The bucket of the cell floor(position) (its coordinates as two's complement): the 32-bit xxHash of its three numbers
// [NV: vk_gltf_renderer ec55fd4 shaders/caustics_grid.h.slang:32-35, nvpro_core2 nvshaders/random.h.slang:43-54].
inline unsigned int RtLightTableBucket(unsigned int x, unsigned int y, unsigned int z) {
  const unsigned int prime_2 = 2246822519u;
  const unsigned int prime_3 = 3266489917u;
  const unsigned int prime_4 = 668265263u;
  const unsigned int prime_5 = 374761393u;
  unsigned int hash = z + prime_5 + (x * prime_3);
  hash = ((hash << 17) | (hash >> 15)) * prime_4;
  hash += y * prime_3;
  hash = ((hash << 17) | (hash >> 15)) * prime_4;
  hash = (hash ^ (hash >> 15)) * prime_2;
  hash = (hash ^ (hash >> 13)) * prime_3;
  return (hash ^ (hash >> 16)) & (RT_LIGHT_TABLE_BUCKETS - 1u);
}

#endif  // SRC_GAMES_TWATTILA_RT_LIGHT_TABLE_H_
