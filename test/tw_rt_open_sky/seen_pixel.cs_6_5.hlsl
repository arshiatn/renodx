/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp part 16: 1 where the helper's SeenNow (dlaa_helper/rt_path.hlsli) finds a place of a pixel at that pixel: a hit lies
// anywhere in it, here 0.35 of its 5 mm off its middle, towards another corner in each of four.
#include "../../src/games/twattila/dlaa_helper/rt_path.hlsli"

RWTexture2D<float> found : register(u0, space9);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const float2 corner = 0.35f * 0.005f * ((id.xy & 1u) * 2.f - 1.f);
  uint2 pixel;
  found[id.xy] = (SeenNow(positions[id.xy].xyz + float3(corner.x, 0.f, corner.y), 0.f, pixel) && all(pixel == id.xy)) ? 1.f : 0.f;
}
