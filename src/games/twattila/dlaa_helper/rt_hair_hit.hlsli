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

#include "rt_crossed_strips.hlsli"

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

  float3 normal;
  MeetsRoundPiece(float4(start.xyz, start.w * HAIR_STORED_RADIUS), float4(end.xyz, end.w * HAIR_STORED_RADIUS), ray_start, ray_direction, normal);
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
