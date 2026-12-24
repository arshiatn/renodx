/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A pixel's motion for an upscaler, in render pixels to where its surface was last frame (x right, y down): that of the things drawn
// again for it (placed_motion.hpp; unbound: 0, not written) where they are the final surface, else the game's own velocity (clip space,
// now - before).
#include "./motion.hlsli"

Texture2D<uint2> t_redrawn_motion : register(t5);

float2 FinalMotion(int2 pixel, float depth, float2 velocity, float2 render_size) {
  const uint2 redrawn = t_redrawn_motion.Load(int3(pixel, 0));
  return (MotionTexelWritten(redrawn) && MotionDepthMatches(MotionTexelDepth(redrawn), depth)) ? MotionTexelMotion(redrawn)
                                                                                              : (velocity * float2(-0.5f, 0.5f) * render_size);
}
