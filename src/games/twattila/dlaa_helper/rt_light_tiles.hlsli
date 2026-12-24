/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The local lights' 8 x 8 tile lists (rt_lights.cs_6_5.hlsl, a group a tile; unified PT's U2 calls the same from its
// primary pass): the lights any of the tile's pixels reaches, the list of the first TILE_LIGHTS of them, those before some
// pixel's plane and then those behind every one's, each in the lights' order (without tiles, light_tile_row 0: the first
// TILE_LIGHTS lights), and with LIGHTS_DI the list as a 128-bit set
// (Path-Traced Torch Light's membership: an unlisted light keeps the game's unshadowed light, so RTXDI's target is 0
// for it). The group's barriers are the caller's: TileClear, barrier, TileReach, barrier, TileList, barrier.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_TILES_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_TILES_HLSLI_

static const uint TILE_LIGHTS = 32u;  // a tile's list: the mask's bits
static const uint NO_LIGHT = 0xFFu;

groupshared uint tile_front[4];  // the lights within reach before any of the tile's pixels (128 bits)
groupshared uint tile_reach[4];  // and with those behind them all
groupshared uint tile_list[8];   // the tile's lights, a byte each
groupshared uint tile_size;
#if defined(LIGHTS_DI)
groupshared uint tile_members[4];  // the listed lights (128 bits)
#endif

// Bit `index` of a 128-bit set, and the set with it (selected, not indexed: a vector indexed by a variable goes through
// local memory).
uint SetBit(uint4 set, uint index) {
  const uint word = index >> 5u;
  return (((word == 0u) ? set.x : (word == 1u) ? set.y : (word == 2u) ? set.z : set.w) >> (index & 31u)) & 1u;
}
uint4 WithBit(uint4 set, uint index) {
  const uint word = index >> 5u;
  const uint bit = 1u << (index & 31u);
  return set | uint4((word == 0u) ? bit : 0u, (word == 1u) ? bit : 0u, (word == 2u) ? bit : 0u, (word == 3u) ? bit : 0u);
}

// The tile's list's light at `slot`.
uint ListLight(uint slot) {
  return (tile_list[slot >> 2u] >> ((slot & 3u) * 8u)) & 0xFFu;
}

// Light `light`'s place in the last trace's list (b4's light_previous; NO_LIGHT: new), for rt_lights' kept shadows and
// DI's light translation (rt_di_surface.hlsli).
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:139 RAB_TranslateLightIndex's current-to-previous map, from
// b4's light_previous bytes (selected, not indexed). ours: macros, not a function, so rt_lights' loop expands them
// where its inline copy sat and its DXIL stays byte-equal (a function here reordered two rt_lights builds' dx.op
// declarations, hs_1204): LIGHT_PREVIOUS_WORDS declares the caller-named `words` and `lane`, then LIGHT_PREVIOUS_BYTE
// reads them for the byte (khs2_1204 N5: no names declared behind the caller's back).
#define LIGHT_PREVIOUS_WORDS(light, words, lane)     \
  const uint4 words = light_previous[(light) >> 4u]; \
  const uint lane = ((light) >> 2u) & 3u;
#define LIGHT_PREVIOUS_BYTE(light, words, lane)                                                                    \
  ((((lane == 0u) ? words.x : (lane == 1u) ? words.y : (lane == 2u) ? words.z : words.w) >> (((light) & 3u) * 8u)) \
   & 0xFFu)

// Word `word` of tile `tile`'s list in the mask and the history.
uint2 TileWord(uint2 tile, uint word) {
  return uint2((tile.x * 4u) + (word & 3u), light_tile_row + (tile.y * 2u) + (word >> 2u));
}

// The group's sets empty (`index` the thread's in the group).
// ours: rt_lights' tile build, moved here unchanged as functions (commit:2841222cf) for LIGHTS_DI and unified PT.
void TileClear(uint index) {
  if (index < 4u) tile_front[index] = 0u;
  if (index < 4u) tile_reach[index] = 0u;
  if (index < 8u) tile_list[index] = 0xFFFFFFFFu;
#if defined(LIGHTS_DI)
  if (index < 4u) tile_members[index] = 0u;
#endif
}

// How many of a 128-bit set's bits are set.
uint SetCount(uint4 set) {
  const uint4 counts = countbits(set);
  return counts.x + counts.y + counts.z + counts.w;
}

// A pixel's reached lights into the tile's, `front`: those before its plane.
// ours: rt_lights' tile build, moved here unchanged as functions (commit:2841222cf).
void TileReach(uint4 front, uint4 reached) {
  if (front.x != 0u) InterlockedOr(tile_front[0], front.x);
  if (front.y != 0u) InterlockedOr(tile_front[1], front.y);
  if (front.z != 0u) InterlockedOr(tile_front[2], front.z);
  if (front.w != 0u) InterlockedOr(tile_front[3], front.w);
  if (reached.x != 0u) InterlockedOr(tile_reach[0], reached.x);
  if (reached.y != 0u) InterlockedOr(tile_reach[1], reached.y);
  if (reached.z != 0u) InterlockedOr(tile_reach[2], reached.z);
  if (reached.w != 0u) InterlockedOr(tile_reach[3], reached.w);
}

// The tile's list: the first TILE_LIGHTS of the lights it reaches (without tiles every light), those before some pixel's
// plane first (a light behind them all lights only bumps and grass: it takes no other's place) [OURS OP-282:
// order only; Olsson et al. 2012 drop the lights behind a cluster's normals, Bevy's assign.rs:299-321 sorts, then cuts], each part
// in the lights' order, a light's slot the count of those before it. Every thread places two (lights index and index + 64) into their bytes
// (one thread's loop over all of them kept 63 waiting at the barrier); with LIGHTS_DI each listed one into the members.
// ours: rt_lights' tile list (commit:2841222cf), placed by every thread, two lights each.
void TileList(uint index, uint count, bool tiled) {
  const uint4 front = uint4(tile_front[0], tile_front[1], tile_front[2], tile_front[3]);
  const uint4 behind = uint4(tile_reach[0], tile_reach[1], tile_reach[2], tile_reach[3]) & ~front;
  const uint front_count = SetCount(front);
  if (index == 0u) {
    tile_size = min(tiled ? (front_count + SetCount(behind)) : count, TILE_LIGHTS);
  }
  [unroll]
  for (uint pair = 0u; pair < 2u; ++pair) {
    const uint light = index + (pair * 64u);
    const bool in_front = SetBit(front, light) != 0u;
    const uint4 tile = in_front ? front : behind;
    if (light >= count || (tiled && SetBit(tile, light) == 0u)) continue;
    const uint word = light >> 5u;
    const uint before = countbits(((word == 0u) ? tile.x : (word == 1u) ? tile.y : (word == 2u) ? tile.z : tile.w) & ((1u << (light & 31u)) - 1u))
                        + ((word > 0u) ? countbits(tile.x) : 0u) + ((word > 1u) ? countbits(tile.y) : 0u) + ((word > 2u) ? countbits(tile.z) : 0u);
    const uint slot = tiled ? ((in_front ? 0u : front_count) + before) : light;
    if (slot >= TILE_LIGHTS) continue;
    const uint shift = (slot & 3u) * 8u;
    InterlockedAnd(tile_list[slot >> 2u], (light << shift) | ~(0xFFu << shift));
#if defined(LIGHTS_DI)
    InterlockedOr(tile_members[word], 1u << (light & 31u));
#endif
  }
}

#if defined(LIGHTS_DI) || defined(PATH_DI)
// Path-Traced Torch Light (PT DI step 4c): each tile's listed lights (tile_members, rt_lights' LIGHTS_DI build), read
// by the DI passes (rt_rtxdi_bridge.hlsli's PATH_DI part).
RWTexture2D<uint4> di_members : register(u77);
#include "../rt_light_table.h"  // RT_LIGHT_LIST_MARKER
// The light history's word at a pixel the DI passes light (rt_lights): no exact pixel's (at most LIGHT_RAYS_ALWAYS of
// its bits 0).
static const uint DI_PIXEL_WORD = 0u;
// path_flags in a trace: every surface pixel is a DI pixel, however few torches it reaches: the sun is in its memory (dlaa_bridge.h
// RT_DI_SUN) [NV: RTXDI FullSample DI\GenerateInitialSamples.hlsl:52, a reservoir at every surface].
static const uint PATH_LIGHT_MEMORY = 262144u;

// Whether this frame's light can be the game's formula: the sun texture's texel 2 w holds the game's HDR state (0.004:
// HDR, 1: its SDR constants; 0: not written yet, the first frame or a host without it: no DI, tw_point_light.hlsli).
// ours: no DI before the addon has sent the game's HDR state, so DiLight always has its diffuse scale.
bool DiShadedFrame() {
  const float diffuse_scale = sun[uint2(SUN_LIGHT_TEXEL, 0)].w;
  return diffuse_scale > 0.f && diffuse_scale <= 1.f;
}
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_TILES_HLSLI_
