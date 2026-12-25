/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp part 3: the light the helper's paths read (dlaa_helper/rt_path.hlsli HitLight) at each pixel's own place.
#include "../../src/games/twattila/dlaa_helper/rt_path.hlsli"

RWTexture2D<float4> found : register(u0, space9);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const float3 place = positions[id.xy].xyz;
  float3 light_there;
  const bool known = HitLight(place, place, 0.f, light_there, false);
  found[id.xy] = float4(light_there, known ? 1.f : 0.f);
}
