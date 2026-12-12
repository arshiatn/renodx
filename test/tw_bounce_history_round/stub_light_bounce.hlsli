/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tw_bounce_history_round's host for the Light Bounce resolve (twattila/light_bounce_resolve.hlsli, the real file): a
// still camera over one surface 4 m away, each texel its own pixel (scale 1), so the history is read back at the same
// texel with no blend (BounceHistory's bilinear weights 1, 0, 0, 0).
float3 BounceViewPositionAt(int2 pixel, float depth) {
  return float3(float2(pixel) + 0.5f, 4.f);
}

float3 BouncePrevious(float3 position) {
  return float3(position.xy, 4.f);
}
