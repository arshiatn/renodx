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
}
RWByteAddressBuffer u_rows : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint4 row = g_rows[id.x];
  for (uint edit = 0; edit < 4; ++edit) {
    if (g_edit_rows[edit].x != id.x) continue;
    const float4 value = asfloat(row);
    const uint4 kind = g_edit_components[edit];
    row = (kind == 1) ? asuint(value * g_step.xyxy) : ((kind == 2) ? asuint(round(value * g_pixels.xyxy)) : row);
  }
  u_rows.Store4(id.x * 16, row);
}
