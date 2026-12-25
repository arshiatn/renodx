/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The texel of what moves on its own (motion_object.ps, motion_unit_pixel.hlsli): its motion in render pixels to where it was last
// frame, 0 behind last frame's camera [NV: Donut motion_vectors.hlsli:28-39], with its depth (twattila/motion.hlsli MotionTexel).
#ifndef SRC_GAMES_TWROMEREMASTERED_MOTION_PIXEL_HLSLI_
#define SRC_GAMES_TWROMEREMASTERED_MOTION_PIXEL_HLSLI_

#include "../twattila/motion.hlsli"
#define MOTION_PRECISE
#include "./motion_common.hlsli"

uint2 MotionOf(MotionVertex pixel)
{
  float2 motion = 0.f;
  // What stands still under a still camera: 0 to the last bit. Asked, not left to a `precise` difference: that would reach the
  // cut-out in front of it (motion_unit_pixel.hlsli), whose sums are then no longer the game's.
  if (pixel.before.z > 0.f && any(pixel.before != pixel.now)) {
    const float2 moved = pixel.before.xy / pixel.before.z - pixel.now.xy / pixel.now.z;
    if (all(isfinite(moved))) motion = moved;
  }
  return MotionTexel(motion, pixel.position.z);
}

#endif  // SRC_GAMES_TWROMEREMASTERED_MOTION_PIXEL_HLSLI_
