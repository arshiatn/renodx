/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The full-size pixel a texel of the game's reflection pass stands for. At half size (g_buffers_scale 0.5) one whole pixel
// of its 2 x 2, whose depth, position and normal the texel takes, so its ray starts on that pixel's surface [NV: DLSS-RR
// Integration Guide 310.9.16 3.4.9: "Specular Ray Origin must be on the Primary Surface"; the pixel is NVIDIA's RTXPT's,
// Rtxpt/Shaders/IntroSample/IntroSampleCommon.hlsli:118-134 HalfToFullRes, all four of the 2 x 2 in turn]. The game's own
// reads stand on the corner of the four: another pixel's depth for a place on none of them.
#ifndef SRC_GAMES_TWATTILA_REFLECTION_PIXEL_HLSLI_
#define SRC_GAMES_TWATTILA_REFLECTION_PIXEL_HLSLI_

uint2 ReflectionPixel(uint2 texel, float buffers_scale, float2 view_size) {
  if (buffers_scale == 1.f) return texel;
  return min(texel * 2u + uint2(texel.y & 1u, texel.x & 1u), uint2(view_size) - 1u);
}

#endif  // SRC_GAMES_TWATTILA_REFLECTION_PIXEL_HLSLI_
