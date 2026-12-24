/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_UNREAL_MOTION_HLSLI_
#define SRC_GAMES_TWATTILA_UNREAL_MOTION_HLSLI_

// The motion of what the wind moves (unreal_motion.hpp; its picture unbound: 0) at a pixel whose depth is `scene_depth`: last frame's place minus
// this frame's, NDC, without jitter. False: none there, or something else was drawn in front of it since.
bool OwnMotion(uint2 stored, float scene_depth, out float2 ndc) {
  // A 24-bit depth's rounding, and a float's next to 1.
  static const float DEPTH_STEP = 2.f / 16777216.f;
  ndc = f16tof32(uint2(stored.x & 0xFFFFu, stored.x >> 16));
  return stored.y != 0u && abs(asfloat(stored.y) - scene_depth) <= DEPTH_STEP && all(isfinite(ndc));
}

#endif  // SRC_GAMES_TWATTILA_UNREAL_MOTION_HLSLI_
