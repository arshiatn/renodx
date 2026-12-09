/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The local lights' 8 x 8 tile lists (rt_lights.cs_6_5.hlsl, a group a tile; unified PT's U2 calls the same from its
// primary pass): the lights any of the tile's pixels reaches, the list of the first TILE_LIGHTS of them in the lights'
// order (without tiles, light_tile_row 0: the first TILE_LIGHTS lights), and with LIGHTS_DI the list as a 128-bit set
// (Path-Traced Torch Light's membership: an unlisted light keeps the game's unshadowed light, so RTXDI's target is 0
// for it). The group's barriers are the caller's: TileClear, barrier, TileReach, barrier, TileList, barrier.
// R-930: TILE_LIGHTS 64, a pixel's bits 64 (two words: bits 32-63 in the mask's high plane, MaskHighWord) and a tile's
// list 16 words (TileWord), where the mask has that plane (dlaa_bridge.h LightMaskHeight); else WORD_SLOTS (32) as before.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_TILES_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_TILES_HLSLI_

static const uint TILE_LIGHTS = 64u;  // a tile's list: the mask's bits (two words)
static const uint WORD_SLOTS = 32u;   // a word's: the list without the mask's high plane (an older addon) or without tiles
static const uint NO_LIGHT = 0xFFu;

groupshared uint tile_reach[4];  // the lights any of the tile's pixels reaches (128 bits)
groupshared uint tile_list[16];  // the tile's lights, a byte each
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

// Bit `slot` of a pixel's 64 slot bits (x the list's lights 0-31, y 32-63), and the bits with it (selected, as SetBit).
uint SlotBit(uint2 slots, uint slot) {
  return (((slot < 32u) ? slots.x : slots.y) >> (slot & 31u)) & 1u;
}
uint2 WithSlot(uint2 slots, uint slot) {
  const uint bit = 1u << (slot & 31u);
  return slots | uint2((slot < 32u) ? bit : 0u, (slot < 32u) ? 0u : bit);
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

// Word `word` of tile `tile`'s list in the mask and the history: words 0-7 at column tile x * 4 + (word & 3), row
// light_tile_row + tile y * 2 + ((word >> 2) & 1); words 8-15 half the mask's width (LightMaskWidth: the textures' tiles x
// 4) further right.
uint2 TileWord(uint2 tile, uint word) {
  uint textures_width, textures_height;
  positions.GetDimensions(textures_width, textures_height);
  return uint2(((word >> 3u) * (((textures_width + 7u) >> 3u) * 4u)) + (tile.x * 4u) + (word & 3u), light_tile_row + (tile.y * 2u) + ((word >> 2u) & 1u));
}

// A pixel's bits 32-63 in the mask and the history: the high plane below the tiles' rows (dlaa_bridge.h LightMaskHeight).
uint2 MaskHighWord(uint2 pixel) {
  return uint2(pixel.x, light_tile_row + (((light_tile_row + 7u) >> 3u) * 2u) + pixel.y);
}

// The group's sets empty (`index` the thread's in the group).
// ours: rt_lights' tile build, moved here unchanged as functions (commit:2841222cf) for LIGHTS_DI and unified PT.
void TileClear(uint index) {
  if (index < 4u) tile_reach[index] = 0u;
  if (index < 16u) tile_list[index] = 0xFFFFFFFFu;
#if defined(LIGHTS_DI)
  if (index < 4u) tile_members[index] = 0u;
#endif
}

// A pixel's reached lights into the tile's.
// ours: rt_lights' tile build, moved here unchanged as functions (commit:2841222cf).
void TileReach(uint4 reached) {
  if (reached.x != 0u) InterlockedOr(tile_reach[0], reached.x);
  if (reached.y != 0u) InterlockedOr(tile_reach[1], reached.y);
  if (reached.z != 0u) InterlockedOr(tile_reach[2], reached.z);
  if (reached.w != 0u) InterlockedOr(tile_reach[3], reached.w);
}

// The tile's list: the first `tile_lights` (TILE_LIGHTS, or WORD_SLOTS) of the lights it reaches (without tiles every
// light) in the lights' order, a light's slot the count of those before it. Every thread places two (lights index and index + 64) into their bytes
// (one thread's loop over all of them kept 63 waiting at the barrier); with LIGHTS_DI each listed one into the members.
// ours: rt_lights' tile list (commit:2841222cf), placed by every thread, two lights each.
void TileList(uint index, uint count, bool tiled, uint tile_lights) {
  const uint4 tile = uint4(tile_reach[0], tile_reach[1], tile_reach[2], tile_reach[3]);
  if (index == 0u) {
    tile_size = min(tiled ? (countbits(tile.x) + countbits(tile.y) + countbits(tile.z) + countbits(tile.w)) : count, tile_lights);
  }
  [unroll]
  for (uint pair = 0u; pair < 2u; ++pair) {
    const uint light = index + (pair * 64u);
    if (light >= count || (tiled && SetBit(tile, light) == 0u)) continue;
    const uint word = light >> 5u;
    const uint before = countbits(((word == 0u) ? tile.x : (word == 1u) ? tile.y : (word == 2u) ? tile.z : tile.w) & ((1u << (light & 31u)) - 1u))
                        + ((word > 0u) ? countbits(tile.x) : 0u) + ((word > 1u) ? countbits(tile.y) : 0u) + ((word > 2u) ? countbits(tile.z) : 0u);
    const uint slot = tiled ? before : light;
    if (slot >= tile_lights) continue;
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
// The light history's word at a pixel the DI passes light (rt_lights): no exact pixel's (at most LIGHT_RAYS_ALWAYS of
// its bits 0).
static const uint DI_PIXEL_WORD = 0u;

// Whether this frame's light can be the game's formula: the sun texture's texel 2 w holds the game's HDR state (0.004:
// HDR, 1: its SDR constants; 0: not written yet, the first frame or a host without it: no DI, tw_point_light.hlsli).
// ours: no DI before the addon has sent the game's HDR state, so DiLight always has its diffuse scale.
bool DiShadedFrame() {
  const float diffuse_scale = sun[uint2(SUN_LIGHT_TEXEL, 0)].w;
  return diffuse_scale > 0.f && diffuse_scale <= 1.f;
}
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_TILES_HLSLI_
