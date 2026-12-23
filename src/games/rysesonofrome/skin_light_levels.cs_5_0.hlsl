/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Natural Skin Light's fixed set (skin_light.hpp, shaders/skin01): the first of the levels its points read, at half the size
// of the skin's light: one slice for each kind of skin, the light of the pixels of that kind (0 for the others) and their
// share. The smaller levels are its means, so a level's light over its share is that kind's alone.
#include "./shaders/skin_curve.hlsli"

RWTexture2DArray<float4> levels : register(u0);

[numthreads(8, 8, 3)]
void main(uint3 id : SV_DispatchThreadID) {
  uint3 size;
  levels.GetDimensions(size.x, size.y, size.z);
  if (any(id.xy >= size.xy)) return;
  float4 light = 0.f;
  [unroll]
  for (uint i = 0u; i < 4u; ++i) {
    const int3 pixel = int3(2u * id.xy + uint2(i & 1u, i >> 1u), 0);  // past an odd size: mark 0, no skin
    if (SkinKind(_tex2.Load(pixel).w) == id.z) light += float4(_tex0.Load(pixel).rgb, 1.f);
  }
  levels[id] = 0.25f * light;
}
