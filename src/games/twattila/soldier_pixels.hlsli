/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The motion of the visible soldiers' pixels, made after the draws from what those left there: the number of the record
// and of the triangle (soldier_passes.hpp; dxbc.hpp AddDrawNumbers). NVIDIA's form: RTXDI FullSample
// RasterizedGBuffer.hlsl (ps_main: the triangle and its weights; getGeometryFromHit reads both frames' vertices,
// GetMotionVector takes both places). D3D11 has no SV_Barycentrics: the weights come from the triangle's three clip
// positions at the pixel (Olano and Greer 1997, "Triangle Scan Conversion using 2D Homogeneous Coordinates"; Burns and
// Hunt 2013, "The Visibility Buffer", JCGT 2(2)).
#ifndef SRC_GAMES_TWATTILA_SOLDIER_PIXELS_HLSLI_
#define SRC_GAMES_TWATTILA_SOLDIER_PIXELS_HLSLI_

#include "./soldier_past.hlsli"

// The meshes one dispatch can read; a frame with more takes one more dispatch each time (soldier_passes.hpp).
#define SOLDIER_MESH_BUFFERS 16

cbuffer soldier_pixels_dispatch : register(b1)
{
  uint soldier_dispatch;         // which one this is; the first one also hands on what no soldier's draw wrote
  uint soldier_draw_blocks;      // the frame's blocks (soldier_block_draws)
  uint soldier_first_triangles;  // soldier_corners.cs: the dispatch's first group in soldier_triangle_groups
  uint soldier_pixels_unused;
}

// A draw, SOLDIER_DRAW_TEXELS: (first record, records, first index, triangles), (base vertex, a vertex buffer's offset and
// stride in words, flags), (words of a vertex up to its place, bones, weights; the bone page's slot), (its page's width, its
// first cell and its first entry in the corners' lists, the cells - 1).
static const uint SOLDIER_DRAW_TEXELS = 4u;
static const uint DRAW_INDEX_BUFFER = 0xFu;    // the slot in its dispatch
static const uint DRAW_VERTEX_SHIFT = 4u;      // 4 bits, the same
static const uint DRAW_FOUR_BONES = 1u << 8;
static const uint DRAW_BY_VERTEX = 1u << 9;    // the triangle's number is its first vertex', else its own
static const uint DRAW_FRONT = 1u << 10;       // front faces are drawn (clockwise ones)
static const uint DRAW_BACK = 1u << 11;
static const uint DRAW_READABLE = 1u << 12;    // else its soldiers' motion is not known
static const uint DRAW_DISPATCH_SHIFT = 16u;

Buffer<uint> soldier_indices[SOLDIER_MESH_BUFFERS] : register(t16);
Buffer<uint> soldier_vertices[SOLDIER_MESH_BUFFERS] : register(t32);

// D3D11 indexes no array of buffers by a value (SM 5.0: a resource's index is a literal).
#define SOLDIER_CASE(buffers, slot, at) case slot: return buffers[slot][at];
#define SOLDIER_READ(buffers, slot, at)                                                               \
  [forcecase]                                                                                         \
  switch (slot) {                                                                                     \
    SOLDIER_CASE(buffers, 0, at) SOLDIER_CASE(buffers, 1, at) SOLDIER_CASE(buffers, 2, at)            \
    SOLDIER_CASE(buffers, 3, at) SOLDIER_CASE(buffers, 4, at) SOLDIER_CASE(buffers, 5, at)            \
    SOLDIER_CASE(buffers, 6, at) SOLDIER_CASE(buffers, 7, at) SOLDIER_CASE(buffers, 8, at)            \
    SOLDIER_CASE(buffers, 9, at) SOLDIER_CASE(buffers, 10, at) SOLDIER_CASE(buffers, 11, at)          \
    SOLDIER_CASE(buffers, 12, at) SOLDIER_CASE(buffers, 13, at) SOLDIER_CASE(buffers, 14, at)         \
    default: return buffers[15][at];                                                                  \
  }

uint SoldierIndex(uint slot, uint at)
{
  SOLDIER_READ(soldier_indices, slot, at)
}

uint3 SoldierIndices(uint slot, uint first)
{
  return uint3(SoldierIndex(slot, first), SoldierIndex(slot, first + 1u), SoldierIndex(slot, first + 2u));
}

#endif  // SRC_GAMES_TWATTILA_SOLDIER_PIXELS_HLSLI_
