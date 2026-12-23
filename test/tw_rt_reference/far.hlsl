/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The reference's rays with REF_NO_END (rt_reference.hlsli) for tests.cpp's part 8: one path a texel from the middle of a
// closed solid box, 24 km a side, under a sky and a sun of 1: no light can come in, so every texel's is exactly 0. A ray that
// ends at 10 km brings the sky (the first and the later ones) or the sun.
#include "rt_reference.hlsli"

RWStructuredBuffer<uint> texel_counts : register(u100);  // the texels, those with light, the rays past the candidates' cap

[numthreads(8, 8, 1)]
void main(uint3 t : SV_DispatchThreadID) {
  if (t.x >= ref_f || t.y >= ref_g) return;
  uint overflow = 0u;
  uint cut = 0u;
  uint inside = 0u;
  const float3 normal = float3(0.f, 1.f, 0.f);
  const float3 direction = RefCosineDirection(normal, float2(RefRandom(t.xy, 0u, 0u), RefRandom(t.xy, 0u, 1u)));
  const float3 light = RefIncoming(0.f, direction, normal, RefFarRange(), false, false, false, t.xy, 0u, overflow, cut, inside);
  InterlockedAdd(texel_counts[0], 1u);
  if (any(light != 0.f)) InterlockedAdd(texel_counts[1], 1u);
  if (overflow != 0u) InterlockedAdd(texel_counts[2], overflow);
}
