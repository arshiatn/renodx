/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_EFFECT_SHEETS_HLSLI_
#define SRC_GAMES_TWATTILA_EFFECT_SHEETS_HLSLI_

// The games' effect sheets: one picture each that many effects are cut from, a slice of the particles' texture array (g_tex_diffuse).
// The slices' numbers are another set on every map, so a sheet is known by its content.
// [NV: RTX Remix a437ee8: effects are sorted by lists of the game's own pictures, each known by its content (rtx_options.h:206
// particleTextures, rtx_types.cpp:389-430; the hash d3d9_common_texture.cpp:677-685).]
// [OURS OP-631: how the content is compared. Hers is a hash of all of mip 0. Here the picture is a slice on the card (lower texture
// settings have no mip 0, reading it back comes frames late) and the games and mods packed the same picture in three ways. So five
// texels' alpha of the level 16 texels wide. In every effect picture of Attila, Thrones of Britannia and Medieval Kingdoms 1212 AD the
// sheet itself lies within 1.5 of GLOW_CELLS_A and 0 of FLAME_CELLS_V1, the nearest other picture 45.5 and 33.7 away.]
struct SheetTexel {
  int2 place;   // of the level 16 texels wide
  float alpha;  // of 255
};

// glow_cells_a: sparks, embers, rain, snow, insects.
static const SheetTexel GLOW_CELLS_A[5] = {{int2(8, 8), 65.f}, {int2(12, 6), 0.f}, {int2(9, 8), 75.5f}, {int2(8, 9), 65.f}, {int2(4, 5), 0.f}};
// flame_cells_v1: blood mist, sandstorm, parts of lightning, rain and fire.
static const SheetTexel FLAME_CELLS_V1[5] = {{int2(3, 3), 52.f}, {int2(7, 3), 0.f}, {int2(4, 3), 52.f}, {int2(6, 9), 0.f}, {int2(12, 4), 58.f}};
static const float SHEET_BAR = 16.f;

bool OnSheet(Texture2DArray<float4> pictures, SheetTexel sheet[5], uint slice, uint level, float bar) {
  float furthest = 0.f;
  [unroll]
  for (uint index = 0u; index < 5u; ++index) {
    furthest = max(furthest, abs(pictures.Load(int4(sheet[index].place, slice, level)).w * 255.f - sheet[index].alpha));
  }
  return furthest < bar;
}

#endif  // SRC_GAMES_TWATTILA_EFFECT_SHEETS_HLSLI_
