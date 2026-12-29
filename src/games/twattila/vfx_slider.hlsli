/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_VFX_SLIDER_HLSLI_
#define SRC_GAMES_TWATTILA_VFX_SLIDER_HLSLI_

// The game's picture array sorted by content (effect_sheets.cs_5_0.hlsl): a bit a picture. b7 unbound: none on either list.
cbuffer effect_sheets : register(b7) {
  uint4 g_spark_sheets[16];
  uint4 g_haze_sheets[16];
}

// The VFX Brightness slider of an emitter's effect (`behaviour`: its row of behaviour_mask; x 0x20000: it has a picture, y the
// picture's number).
float VfxSliderOf(uint4 behaviour) {
  if ((behaviour.x & 0x00020000u) == 0u) return VfxBaseBrightness;
  const uint2 at = uint2((behaviour.y >> 7u) & 15u, (behaviour.y >> 5u) & 3u);
  const uint bit = 1u << (behaviour.y & 31u);
  if ((g_spark_sheets[at.x][at.y] & bit) != 0u) return VfxSnowBrightness;
  if ((g_haze_sheets[at.x][at.y] & bit) != 0u) return VfxWeatherBrightness;
  return VfxBaseBrightness;
}

#endif  // SRC_GAMES_TWATTILA_VFX_SLIDER_HLSLI_
