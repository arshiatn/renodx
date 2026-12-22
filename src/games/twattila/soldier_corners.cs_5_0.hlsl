/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Which triangles of a mesh begin with a vertex: the lists soldier_pixels.cs finds a triangle in where a draw's vertex shader
// numbers it, by its first vertex (D3D11 hands a pixel shader the first vertex' value of what is not interpolated). A mesh has
// as many cells as a power of two of its triangles; a vertex' cell is its number's last bits, so vertices that follow each
// other, as a mesh's do, have one each.
#include "./soldier_pixels.hlsli"

// 64 triangles of a mesh: (their first index, their first entry, the mesh's first cell, triangles | index buffer << 8 | its
// cells' bits << 16).
Buffer<uint4> soldier_triangle_groups : register(t0);

RWBuffer<uint> soldier_corner_cells : register(u0);     // the last entry + 1
RWBuffer<uint2> soldier_corner_entries : register(u1);  // one a triangle: (its first vertex, the next entry + 1)

[numthreads(64, 1, 1)]
void main(uint in_group : SV_GroupIndex, uint3 group : SV_GroupID)
{
  const uint4 triangles = soldier_triangle_groups[soldier_first_triangles + group.x];
  if (in_group >= (triangles.w & 0xFFu)) return;
  const uint vertex = SoldierIndex((triangles.w >> 8) & 0xFu, triangles.x + in_group * 3u);
  const uint entry = triangles.y + in_group;
  uint next;
  InterlockedExchange(soldier_corner_cells[triangles.z + (vertex & ((1u << (triangles.w >> 16)) - 1u))], entry + 1u, next);
  soldier_corner_entries[entry] = uint2(vertex, next);
}
