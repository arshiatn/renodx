/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smoke shadows without rays (smoke_map.hpp): a puff, as a point (no vertex buffer; the geometry shader reads it).
uint main(uint vertex : SV_VertexID) : TEXCOORD0
{
  return vertex;
}
