/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Put behind the last include of the copies of rt_fog_march.hlsl and rt_fog_cells.hlsl that tests.cpp builds: a formula in place of every
// ray, and three counters.
#ifndef TEST_TW_FOG_MARCH_FORMULA_HLSLI_
#define TEST_TW_FOG_MARCH_FORMULA_HLSLI_

cbuffer TestNumbers : register(b0, space9) {
  uint test_wall;     // TEST_*, tests.cpp Wall
  float test_dark;    // TEST_STRIPES: the dark share; TEST_NEAREST
  uint2 test_unused;
  float4 test_plane;
};
RWStructuredBuffer<uint> test_counts : register(u0, space9);  // rays, torch steps, of them held at the clamp

static const uint TEST_SHUT = 1u;     // every ray meets something
static const uint TEST_STRIPES = 2u;  // rays from the first `test_dark` of each stripe, w units wide along xyz
static const uint TEST_SHEET = 3u;    // a plane: dot(place, xyz) = w
static const uint TEST_SQUARES = 4u;  // the plane x = w with every other square of 8 x 8 units open
static const uint TEST_NEAREST = 5u;  // rays from more than test_dark units along xyz before or behind w

static uint test_counted = 0u;  // a planted fault's own counter of steps

bool TestOccluded(float3 origin, float3 direction, float range) {
  InterlockedAdd(test_counts[0], 1u);
  if (test_wall == TEST_SHUT) return true;
  if (test_wall == TEST_STRIPES) return frac(dot(origin, test_plane.xyz) / test_plane.w) < test_dark;
  if (test_wall == TEST_NEAREST) return abs(dot(origin, test_plane.xyz) - test_plane.w) > test_dark;
  if (test_wall == TEST_SHEET || test_wall == TEST_SQUARES) {
    const float before = dot(origin, test_plane.xyz) - test_plane.w;
    const float behind = before + dot(direction, test_plane.xyz) * range;
    if (before * behind >= 0.f) return false;
    if (test_wall == TEST_SHEET) return true;
    const float3 at = origin + direction * (range * before / (before - behind));
    return ((int(floor(at.y / 8.f)) + int(floor(at.z / 8.f))) & 1) == 0;
  }
  return false;
}
#undef OCCLUDED_KIND_A
#define OCCLUDED_KIND_A(origin, direction, range, instances) TestOccluded(origin, direction, range)
#define SunCardsBlock(origin, direction, range) false

// The brightness clamp's share, counted.
float TestClampShare(float share) {
  InterlockedAdd(test_counts[1], 1u);
  if (share < 1.f) InterlockedAdd(test_counts[2], 1u);
  return share;
}

// The middle of a light cell (a planted fault's ray start).
float3 TestMiddle(uint3 cell) {
  float4 right, up;
  FogCellRows(view_projection[0], view_projection[1], view_projection[3], right, up);
  return SmokeCellPlace((float3(cell) + 0.5f) / float3(FogCells()), sun[uint2(1, 0)].xyz, right, up, view_projection[3], fog_cells_near, FOG_CELL_RANGE);
}

#endif  // TEST_TW_FOG_MARCH_FORMULA_HLSLI_
