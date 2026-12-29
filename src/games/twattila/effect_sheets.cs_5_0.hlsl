/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Which slices of the particles' texture array are which effect sheet (effect_sheets.hpp asks once an array, and again after a write
// into it): a bit a slice in each list. Lists, not numbers: two slices may hold the same picture (the games' own packs do).
#include "./effect_sheets.hlsli"

Texture2DArray<float4> pictures : register(t0);  // the game's own view: its numbers are the emitters'
RWByteAddressBuffer sheets : register(u0);       // vfx_slider.hlsli's constants: 64 words of sparks, 64 of haze

// A thread a word, a bit a picture: 2048, the most an array has in D3D11.
[numthreads(64, 1, 1)]
void main(uint word : SV_DispatchThreadID) {
  uint width, height, layers, levels;
  pictures.GetDimensions(0u, width, height, layers, levels);
  const uint level = firstbithigh(max(width, 16u)) - 4u;
  uint2 found = 0u;
  if (level < levels && (width >> level) == 16u && (height >> level) == 16u) {
    for (uint bit = 0u; bit < 32u && word * 32u + bit < layers; ++bit) {
      const uint slice = word * 32u + bit;
      if (OnSheet(pictures, GLOW_CELLS_A, slice, level, SHEET_BAR)) found.x |= 1u << bit;
      if (OnSheet(pictures, FLAME_CELLS_V1, slice, level, SHEET_BAR)) found.y |= 1u << bit;
    }
  }
  sheets.Store(word * 4u, found.x);
  sheets.Store(256u + word * 4u, found.y);
}
