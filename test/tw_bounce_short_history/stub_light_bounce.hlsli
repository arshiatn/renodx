/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tw_bounce_short_history's host for the two passes of the Light Bounce's history (light_bounce_fast.hlsli, light_bounce_resolve.hlsli, the
// real files): a pinhole camera that only turns, so the picture slides by a part of a texel a frame; what moves on its own beside it.
#include "./light_bounce.h"

cbuffer host : register(b11) {
  float2 centre;  // the view's middle, in render pixels
  float2 slide;   // from where a point is to where the last frame showed it, in render pixels
  float focal;    // render pixels
  float last_focal;  // the last camera's, for BounceLastDirection alone
  float2 last_lean;  // how far it looked aside
}

float3 BounceViewPositionAt(int2 pixel, float depth) {
  return float3((float2(pixel) + 0.5f - centre) / focal, 1.f) * depth;
}

float3 BouncePrevious(float3 position) {
  return float3(position.xy / position.z * focal + centre + slide, length(position));
}

float BouncePixelsPerMetre(float distance) {
  return focal / distance;
}

float2 BounceViewportSize() {
  return centre * 2.f;
}

#if defined(BOUNCE_OWN_MOTION)
Texture2D<float4> own_motion : register(t62);  // a texel's: xy as `slide`, z 1: known
Texture2D<uint> materials : register(t64);

bool BounceOwnMotion(int2 pixel, float depth, out float2 motion) {
  const float4 own = own_motion.Load(int3(pixel / (int)LB.scale, 0));
  motion = own.xy;
  return own.z > 0.f;
}

static const uint BOUNCE_STRAND = 2u;
uint BounceMaterial(int2 pixel) {
  return materials.Load(int3(pixel / (int)LB.scale, 0));
}

float2 BounceLastViewportSize() {
  return centre * 2.f;
}
#endif

float3 BounceWorldDirection(float3 direction) {
  return direction;
}

float3 BounceLastDirection(float2 place) {
  return normalize(float3((place - centre) / last_focal + last_lean, 1.f));
}
