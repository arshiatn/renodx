/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// display_twins.hpp's constants: a game buffer's rows as they are, but for up to four whose steps of texels and sizes in
// pixels are made those of the display-size target.
cbuffer game_constants : register(b0) { uint4 g_rows[256]; }
cbuffer edit_settings : register(b1) {
  uint4 g_edit_rows[4];        // x: the row
  uint4 g_edit_components[4];  // 0 kept, 1 a step of texels, 2 a size in whole pixels
  float2 g_step;               // game / twin
  float2 g_pixels;             // twin / game
  float2 g_game_size;          // the game's target
  float2 g_texel;              // 1 / the twin's size
}
RWByteAddressBuffer u_rows : register(u0);

// A step of 1/16 texel or a multiple of it (1 / width, 0.5 / width) is the number the game would have at the twin's size, to the
// bit: a product with the ratio is off in its last bit, which a grid of sprites adds up over its width.
float4 Step(float4 value) {
  const float4 texels = value * g_game_size.xyxy;
  const float4 whole = round(texels * 16.f) / 16.f;
  return (abs(texels - whole) < 1e-3f) ? (whole * g_texel.xyxy) : (value * g_step.xyxy);
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint4 row = g_rows[id.x];
  for (uint edit = 0; edit < 4; ++edit) {
    if (g_edit_rows[edit].x != id.x) continue;
    const float4 value = asfloat(row);
    const uint4 kind = g_edit_components[edit];
    row = (kind == 1) ? asuint(Step(value)) : ((kind == 2) ? asuint(round(value * g_pixels.xyxy)) : row);
  }
  u_rows.Store4(id.x * 16, row);
}
