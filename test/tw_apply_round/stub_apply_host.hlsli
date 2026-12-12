/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tw_apply_round's host for the Light Bounce apply (twattila/light_bounce_apply.hlsli, the real file): one flat surface
// 10 m away facing the camera, albedo 1, so the apply adds the bounce texels' weighted mean (their alpha 10: the same
// distance) x the strength.
static uint bounce_sample = 0u;

float3 BounceViewPosition(int2 texel) {
  return float3(0.f, 0.f, 10.f);
}

float3 BounceViewPositionAt(int2 texel, float depth) {
  return float3(0.f, 0.f, 10.f);
}

float3 BounceViewNormal(int2 texel) {
  return float3(0.f, 0.f, -1.f);
}

float3 BounceDiffuseAlbedo(int2 texel) {
  return 1.f;
}
