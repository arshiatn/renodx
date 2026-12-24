/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Water Caustics, step 2 b: a footprint's light on a slice's texel, added up (blend ONE + ONE). [OURS OP-178: the falloff alone, NVIDIA's text
// names none for water: a tent along both differences, whose neighbours add up to exactly 1 over still water, as the "cloud in cell" of
// particle meshes (Birdsall, Fuss 1969)].
float main(float4 position : SV_Position, float2 place : TEXCOORD0, nointerpolation float light : TEXCOORD1) : SV_Target {
  const float2 share = saturate(1.f - abs(place));
  return light * share.x * share.y;
}
