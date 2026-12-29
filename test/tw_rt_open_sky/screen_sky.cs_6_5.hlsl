/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp parts 3b and 23: Path-Traced Ambient's sky at the surface each pixel shows (dlaa_helper/rt_path.hlsli ScreenSky), facing up.
#include "../../src/games/twattila/dlaa_helper/rt_path.hlsli"

RWTexture2D<float4> screen_sky : register(u0, space9);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  screen_sky[id.xy] = float4(ScreenSky(id.xy, positions[id.xy].xyz, float3(0.f, 1.f, 0.f), 0.f), 1.f);
}
