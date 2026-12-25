/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What a ray met on a strand's crossed strips (rt_hair_triangles.cs_6_5.hlsl; R-2955, R-2953): the round strand they stand for.
// Before the include, in the includer's registers:
//   StructuredBuffer<uint> hair_pieces;           rt_hair_triangles.cs_6_5.hlsl's `pieces`
//   StructuredBuffer<float4> hair_points;         its `points`
//   StructuredBuffer<uint2> hair_walk;            rt_hair_points.cs_6_5.hlsl's `walk`
//   StructuredBuffer<HairCorner> hair_corners;    and `corners`
//   StructuredBuffer<HairMeshStart> hair_meshes;  every mesh's begin in these, in the strands' order
// HAIR_STORED_RADIUS widens the strips; the round strand, the place on it and the way through it all take that same radius, as
// NVIDIA's do: with the bare one 3 % of the rays miss the round strand and 8 % of those that leave it meet its own strips.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_HAIR_HIT_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_HAIR_HIT_HLSLI_

#include "rt_hair_strands.h"

struct HairHit {
  uint mesh;                  // its row in hair_meshes
  uint strand;                // in the buffers
  uint piece;                 // of the strand
  float share;                // of the way from the piece's start to its end
  float3 place;               // on the round strand
  float3 normal;              // the round strand's, turned to the ray's start
  float3 direction;           // the piece's, from its start to its end
  float radius;               // stored: a ray that goes on through the strand starts 2 x it behind `place`
  float2 texture_places[2];   // of its start and its end: a piece may cross a seam, so mix what the texture holds, never these
};

// `strip_triangle`, `barycentrics`: the hit's PrimitiveIndex and barycentrics. The ray: in the strands' space.
HairHit HairPiece(uint strip_triangle, float2 barycentrics, float3 ray_start, float3 ray_direction) {
  HairHit hit;
  const uint piece = hair_pieces[strip_triangle / 4u];
  hit.strand = piece / 16u;
  hit.piece = piece % 16u;
  const uint first = (hit.strand * HAIR_POINTS) + hit.piece;
  const float4 start = hair_points[first];
  const float4 end = hair_points[first + 1u];
  // The even triangles have two corners at the piece's end, the odd ones one.
  hit.share = ((strip_triangle & 1u) == 0u) ? barycentrics.x + barycentrics.y : barycentrics.y;
  hit.radius = lerp(start.w, end.w, hit.share) * HAIR_STORED_RADIUS;
  hit.direction = normalize(end.xyz - start.xyz);

  // The ray against the endless cone round the two ends' spheres, near side [NV: RTXCR-Geometry-Library geometry.hlsli
  // AdjustGeometryNormalDOTS]. In parts along and across the strand: `narrowing` = how much the radius loses over a metre, the
  // sine of the cone's angle; at the height h over the start its skin is (radius - narrowing h) / cosine off the axis. The ray is
  // followed from where it passes the piece's start: far from its own start.
  const float start_radius = start.w * HAIR_STORED_RADIUS;
  const float narrowing = (start_radius - (end.w * HAIR_STORED_RADIUS)) / distance(start.xyz, end.xyz);
  const float cosine = sqrt(max(1.f - (narrowing * narrowing), 1e-6f));
  const float to_start = dot(ray_direction, start.xyz - ray_start);
  const float3 origin = (ray_start - start.xyz) + (ray_direction * to_start);
  const float height = dot(origin, hit.direction);
  const float rise = dot(ray_direction, hit.direction);
  const float3 across = origin - (hit.direction * height);
  const float3 across_way = ray_direction - (hit.direction * rise);
  const float skin = (start_radius - (narrowing * height)) / cosine;
  const float skin_way = -(narrowing * rise) / cosine;
  const float a = dot(across_way, across_way) - (skin_way * skin_way);
  const float b = dot(across, across_way) - (skin * skin_way);
  const float c = dot(across, across) - (skin * skin);
  const float root = (b * b) - (a * c);
  // No hit, or no cone (a short piece whose one end's sphere holds the other's): the ray's own way, as hers.
  float3 normal = ray_direction;
  if (abs(narrowing) < 1.f && root >= 0.f && abs(a) > 1e-12f) {
    const float way = -(b + sqrt(root)) / a;
    // The skin's sign turns the part along the strand over behind the cone's tip.
    if (way + to_start >= 0.f) normal = normalize(((across + (across_way * way)) * cosine) + (hit.direction * (narrowing * (skin + (skin_way * way)))));
  }
  hit.place = lerp(start.xyz, end.xyz, hit.share) + (normal * hit.radius);
  hit.normal = (dot(normal, ray_direction) > 0.f) ? -normal : normal;

  uint meshes;
  uint stride;
  hair_meshes.GetDimensions(meshes, stride);
  hit.mesh = 0u;
  for (uint mesh = 1u; mesh < meshes && hair_meshes[mesh].first_strand <= hit.strand; ++mesh) hit.mesh = mesh;
  [unroll]
  for (uint side = 0u; side < 2u; ++side) {
    const HairWalked walked = HairUnpack(hair_walk[first + side]);
    const uint corner = hair_meshes[hit.mesh].first_corner + walked.corner;
    hit.texture_places[side] = (hair_corners[corner].texture_place * walked.weights.x) + (hair_corners[corner + 1u].texture_place * walked.weights.y)
                               + (hair_corners[corner + 2u].texture_place * walked.weights.z);
  }
  return hit;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_HAIR_HIT_HLSLI_
