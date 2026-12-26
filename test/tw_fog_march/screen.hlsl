/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's readers: the fog draw's own look at the march (src/games/twattila/rt_fog.hlsli FogMarchAt) at every render pixel, sums of
// the march over frames, and what the game's fog holds outside BattleFogStretch. A fault's build takes a changed copy of rt_fog.hlsli.
#define TWATTILA_FOG_MARCH
#if !defined(FOG_FILE)
#define FOG_FILE "../../src/games/twattila/rt_fog.hlsli"
#endif
#include FOG_FILE
#include "../../src/games/twattila/rt_battle_fog.hlsli"

cbuffer ScreenNumbers : register(b0, space9) {
  uint2 screen_size;
  uint screen_block;    // Add's
  uint screen_texels;   // the march's, all
  uint screen_weathers; // Stretch's
};
Texture2D<float4> march_read : register(t0, space9);
StructuredBuffer<float4> weathers : register(t1, space9);  // three a weather: rt_battle_fog.hlsli's a, b, c
RWStructuredBuffer<float4> shown : register(u0, space9);
RWStructuredBuffer<float4> sums : register(u1, space9);

[numthreads(8, 8, 1)]
void Tent(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= screen_size)) return;
  shown[id.y * screen_size.x + id.x] = FogMarchAt(float2(id.xy) + 0.5f);
}

// Adds the march's texels, row by row, to the sums of a block of frames; w: the sun's share.
[numthreads(8, 8, 1)]
void Add(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= screen_size)) return;
  const float4 march = march_read[id.xy];
  sums[screen_block * screen_texels + id.y * screen_size.x + id.x] += float4(march.rgb, (march.a <= FOG_MARCH_NO_DATA) ? march.a : FogShareOf(march.a));
}

// x: the most of the picture the fog covers before the stretch, y: how much more behind it than up to its end; 64 rays a weather.
[numthreads(64, 1, 1)]
void Stretch(uint3 id : SV_DispatchThreadID) {
  if (id.y >= screen_weathers) return;
  const float4 a = weathers[id.y * 3u];
  const float4 b = weathers[id.y * 3u + 1u];
  const float4 c = weathers[id.y * 3u + 2u];
  const float climb = sin((float)(id.x % 16u) / 15.f * 1.6f - 0.6f);  // from 34 degrees down to 57 up
  const float level = sqrt(1.f - climb * climb);
  const float EYES[4] = {2.f, 20.f, 80.f, 300.f};
  const float eye = EYES[id.x / 16u];
  const float way = (climb < 0.f) ? min(eye / -climb, 6000.f) : 6000.f;
  const float2 stretch = BattleFogStretch(a, b, c, way, level, eye, climb);
  const bool any_fog = stretch.x < stretch.y;
  float before = 0.f;
  float inside = 0.f;
  float behind = 0.f;
  for (uint look = 0u; look < 4096u; ++look) {
    const float share = ((float)look + 0.5f) / 4096.f;
    const float at = way * share * share;
    const float covered = BattleFogOf(a, b, c, at, at * level, eye + climb * at).x;
    if (!any_fog || at < stretch.x) {
      before = max(before, covered);
    } else if (at <= stretch.y) {
      inside = max(inside, covered);
    } else {
      behind = max(behind, covered);
    }
  }
  if (any_fog) inside = max(inside, BattleFogOf(a, b, c, stretch.y, stretch.y * level, eye + climb * stretch.y).x);
  shown[id.y * 64u + id.x] = float4(before, max(behind - inside, 0.f), stretch);
}
