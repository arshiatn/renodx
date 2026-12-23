/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smoke shadows without rays (smoke_map.hpp): a puff, as a point (no vertex buffer).
#include "./smoke_map.hlsli"

StructuredBuffer<SmokePuff> puffs : register(t0);

void main(uint vertex : SV_VertexID, out float4 place_radius : TEXCOORD0, out float opacity : TEXCOORD1)
{
  const SmokePuff puff = puffs[vertex];
  place_radius = float4(puff.place, puff.radius);
  opacity = puff.opacity;
}
