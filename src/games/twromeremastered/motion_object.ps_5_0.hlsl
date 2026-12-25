/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The motion of a surface drawn again (motion_banner.vs, motion_grass_*.vs). No cut-out test: where the game's prepass left a pixel
// out, the depth there is another surface's.
#include "./motion_pixel.hlsli"

uint2 main(MotionVertex pixel) : SV_Target0
{
  return MotionOf(pixel);
}
