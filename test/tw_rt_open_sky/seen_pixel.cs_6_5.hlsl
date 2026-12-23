/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp part 16: 1 where the helper's SeenNow (dlaa_helper/rt_path.hlsli) finds a pixel's own place at that pixel.
#include "../../src/games/twattila/dlaa_helper/rt_path.hlsli"

RWTexture2D<float> found : register(u0, space9);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint2 pixel;
  found[id.xy] = (SeenNow(positions[id.xy].xyz, 0.f, pixel) && all(pixel == id.xy)) ? 1.f : 0.f;
}
