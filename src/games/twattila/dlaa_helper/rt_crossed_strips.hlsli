/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A thin round thing as triangles: a straight piece of it becomes two strips that cross at a right angle, four triangles, no corner shared
// [NV: "disjoint orthogonal triangle strips", RTXCR-Geometry-Library CurveTessellation.h; RTXCR samples/pathtracer/shaders/
// morphTargetAnimation.cs.hlsl], and the round body that a hit on them stands for. For strands of hair and for ropes. In our own words.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_CROSSED_STRIPS_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_CROSSED_STRIPS_HLSLI_

#include "rt_hair_strands.h"

// A piece's twelve corners. `start`, `end`: its two ends and their bare radii; the strips are HAIR_STORED_RADIUS as wide, so that a ray from
// any side meets them as often as the round piece in the mean.
// Of its triangles 0 and 2 have the corners start +, end -, end +; 1 and 3 have start +, start -, end -.
void CrossedStrips(float4 start, float4 end, out float3 corners[HAIR_PIECE_CORNERS]) {
  const float3 along = normalize(end.xyz - start.xyz);
  // Across the axis the piece lies least along [PUB: Stark, "Efficient Construction of Perpendicular Vectors without Branching", 2009].
  const float3 sizes = abs(along);
  const bool x_least = sizes.x < sizes.y && sizes.x < sizes.z;
  const bool y_least = !x_least && sizes.y < sizes.z;
  float3 across[2];
  across[0] = normalize(cross(along, float3(x_least ? 1.f : 0.f, y_least ? 1.f : 0.f, (x_least || y_least) ? 0.f : 1.f)));
  across[1] = cross(along, across[0]);
  [unroll]
  for (uint strip = 0u; strip < 2u; ++strip) {
    const float3 from_start = across[strip] * (start.w * HAIR_STORED_RADIUS);
    const float3 from_end = across[strip] * (end.w * HAIR_STORED_RADIUS);
    // Each triangle begins at the piece's start and ends at its end.
    corners[strip * 6u] = start.xyz + from_start;
    corners[strip * 6u + 1u] = end.xyz - from_end;
    corners[strip * 6u + 2u] = end.xyz + from_end;
    corners[strip * 6u + 3u] = start.xyz + from_start;
    corners[strip * 6u + 4u] = start.xyz - from_start;
    corners[strip * 6u + 5u] = end.xyz - from_end;
  }
}

// The ray against the endless cone round the two ends' spheres, near side [NV: RTXCR-Geometry-Library geometry.hlsli IntersectInfiniteCone,
// AdjustGeometryNormalDOTS]. In parts along and across the piece: `narrowing` = how much the radius loses over a metre, the sine of the cone's
// angle; at the height h over the start its skin is (radius - narrowing h) / cosine off the axis. The ray is followed from where it passes the
// piece's start: far from its own start. `start`, `end`: the stored radii with them; `ray_direction`: of length 1.
// False: the ray passes, or the body's entry lies behind its start, as from inside the body [NV: the same, :67-70]; or there is no cone (a short
// piece whose one end's sphere holds the other's). Then `normal` is the ray's own way, as hers.
bool MeetsRoundPiece(float4 start, float4 end, float3 ray_start, float3 ray_direction, out float3 normal) {
  normal = ray_direction;
  const float3 direction = normalize(end.xyz - start.xyz);
  const float narrowing = (start.w - end.w) / distance(start.xyz, end.xyz);
  const float cosine = sqrt(max(1.f - (narrowing * narrowing), 1e-6f));
  const float to_start = dot(ray_direction, start.xyz - ray_start);
  const float3 origin = (ray_start - start.xyz) + (ray_direction * to_start);
  const float height = dot(origin, direction);
  const float rise = dot(ray_direction, direction);
  const float3 across = origin - (direction * height);
  const float3 across_way = ray_direction - (direction * rise);
  const float skin = (start.w - (narrowing * height)) / cosine;
  const float skin_way = -(narrowing * rise) / cosine;
  const float a = dot(across_way, across_way) - (skin_way * skin_way);
  const float b = dot(across, across_way) - (skin * skin_way);
  const float c = dot(across, across) - (skin * skin);
  const float root = (b * b) - (a * c);
  if (!(abs(narrowing) < 1.f && root >= 0.f && abs(a) > 1e-12f)) return false;
  const float way = -(b + sqrt(root)) / a;
  if (way + to_start < 0.f) return false;
  // The skin's sign turns the part along the strand over behind the cone's tip.
  normal = normalize(((across + (across_way * way)) * cosine) + (direction * (narrowing * (skin + (skin_way * way)))));
  return true;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_CROSSED_STRIPS_HLSLI_
