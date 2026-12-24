/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The motion of a surface drawn again (motion_unit.hlsli, motion_banner.vs, motion_grass_*.vs): in render pixels to where it was
// last frame, 0 behind last frame's camera [NV: Donut motion_vectors.hlsli:28-39], with its depth (twattila/motion.hlsli
// MotionTexel). No cut-out test: where the game's prepass left a pixel out, the depth there is another surface's.
#include "../twattila/motion.hlsli"
#include "./motion_common.hlsli"

uint2 main(MotionVertex pixel) : SV_Target0
{
  float2 motion = 0.f;
  if (pixel.before.w > 0.f) {
    // precise: both sides rounded alike, so what stands still under a still camera gives 0.
    precise float2 moved = (pixel.before.xy / pixel.before.w - pixel.now.xy / pixel.now.w) * float2(0.5f, -0.5f) * g_render_size;
    if (all(isfinite(moved))) motion = moved;
  }
  return MotionTexel(motion, pixel.position.z);
}
