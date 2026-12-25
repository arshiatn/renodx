/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental), the planes (light_bounce.hpp): each trace texel's depth buffer value and the normal of the
// depth buffer's own surface there, for light_bounce_trace.hlsli's samples (their patches and the back-face rejection,
// LIGHT_BOUNCE_SCREEN_REACH; packed as the prepared geometry, light_bounce_levels_texel its levels). Drawn between the prepare and the
// levels when the screen-space trace follows. Game-neutral: the
// includer's light_bounce.hlsli first (BounceDepth, BounceViewPositionAt, BounceViewportSize), BOUNCE_SKY_DEPTH (light_bounce_trace) and
// BOUNCE_LIT_ALIKE(texel): whether the surface there is lit alike from both sides (the sign of its depth value, which is never below 0).
// Where nothing is drawn the value stays the sky's own, by which the trace leaves it out.
// The normal is NVIDIA's from depth (depth_normal.hlsli), stored as the prepared geometry, not in 8 bits a channel.
// R-2784: this replaced a rule that took no side missing by over 5% of its step. That one found no plane on far flat ground, where a
// pixel's step is under the depth's rounding: on a battle by day it let 0.36 of the light through, this 0.51, right is 0.56.
#include "./light_bounce.h"

#define DEPTH_NORMAL_DEPTH(texel) BounceDepth(texel)
#define DEPTH_NORMAL_POSITION(texel, depth) BounceViewPositionAt(texel, depth)
#define DEPTH_NORMAL_SIZE int2(BounceViewportSize())
#define DEPTH_NORMAL_SKY BOUNCE_SKY_DEPTH
#include "./depth_normal.hlsli"

void main(float4 v0 : SV_Position0, out uint2 o0 : SV_Target0) {
  const int2 texel = int2(v0.xy) * (int)LB.scale;
  const float depth = BounceDepth(texel);
  const float3 normal = NvidiaPlaneNormal(texel, depth, BounceViewPositionAt(texel, depth));
  float2 octahedron = normal.xy / (abs(normal.x) + abs(normal.y) + abs(normal.z));
  if (normal.z < 0.f) octahedron = (1.f - abs(octahedron.yx)) * ((octahedron >= 0.f) ? 1.f : -1.f);
  // precise: the same plane to the last bit in every shader that finds it this way.
  precise const uint2 encoded = uint2(round(saturate(octahedron * 0.5f + 0.5f) * 65535.f));
  o0 = uint2(asuint(depth) | ((depth != BOUNCE_SKY_DEPTH && BOUNCE_LIT_ALIKE(texel)) ? 0x80000000u : 0u), encoded.x | (encoded.y << 16));
}
