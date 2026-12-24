/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Strands over a game's hair mesh (R-2955, R-2953), a strand a thread: from a seed both ways along the painted direction [PUB: Chai et
// al., "Dynamic Hair Manipulation in Images and Videos", SIGGRAPH 2013], from triangle to triangle over their joined places, so over
// the texture's seams too [PUB: Ray + Sokolov, "Robust Polylines Tracing for N-Symmetry Direction Field on Triangulated Surfaces",
// 2013], to the edge of the cut-out or of the mesh.
// Dispatch HAIR_STRANDS / 64 groups once a mesh and texture. The first strands of it are what fewer strands would be.
// `walk`: HAIR_POINTS places a strand (rt_hair_strands.h HairUnpack), at even shares of the way really walked. A strand whose seed
// never met hair, or whose first step would leave it, has all of them at one place.

#include "rt_hair_strands.h"

StructuredBuffer<HairTriangle> triangles : register(t0);  // rt_hair_strands.hpp MakeHairMesh, not empty
StructuredBuffer<HairCorner> corners : register(t1);      // the corners it was made of
Texture2D<float4> painting : register(t2);                // as rt_hair_direction.cs_6_5.hlsl read it
Texture2D<float2> field : register(t3);                   // and what that wrote
RWStructuredBuffer<uint2> walk : register(u0);
RWStructuredBuffer<HairBlock> blocks : register(u1);  // HAIR_STRANDS / HAIR_BLOCK

cbuffer Dispatch : register(b0) {
  float strand_length;  // the mean one is about as long [OURS OP-319: 0.55 to 1.45 of it]
  float cut_off;        // rt_hair_direction.cs_6_5.hlsl's
};

static const uint STEPS_A_WAY = HAIR_STEPS / 2u;
static const uint TRIANGLES_A_STEP = 6u;  // what is left of a step after them is dropped
// [OURS OP-319: Chai et al. stop below 0.05 of a sum of differences, this sureness is 0 to 1; a guard for odd textures: no strand of
// Attila's hair meets it]
static const float LEAST_SURE = 0.05f;

struct Place {
  uint number;  // of its triangle
  float3 weights;
};

float2 TexturePlace(Place place) {
  const float2 corner_places[3] = triangles[place.number].texture_places;
  return (corner_places[0] * place.weights.x) + (corner_places[1] * place.weights.y) + (corner_places[2] * place.weights.z);
}

// The cut-out at the nearest texel.
bool IsHair(Place place) {
  float2 size;
  painting.GetDimensions(size.x, size.y);
  return max(size.x, size.y) >= float(HAIR_LEAST_TEXELS)
         && painting.Load(uint3(min(frac(TexturePlace(place)) * size, size - 1.f), 0u)).a >= cut_off;
}

// xyz: one metre along the painted strands, in the triangle's plane and to either side; w: how sure. Both between the texels.
float4 Painted(Place place) {
  float2 size;
  painting.GetDimensions(size.x, size.y);
  const float2 texel = (frac(TexturePlace(place)) * size) - 0.5f;
  const float2 first = floor(texel);
  const float2 share = texel - first;
  float3 mean = 0.f;
  [unroll]
  for (uint corner = 0u; corner < 4u; ++corner) {
    const float2 offset = float2(corner & 1u, corner >> 1u);
    const float2 direction = field.Load(uint3(uint2(first + offset + size) % uint2(size), 0u));
    const float2 weights = lerp(1.f - share, share, offset);
    mean += float3(direction, length(direction)) * (weights.x * weights.y);
  }
  // The half of a doubled angle; 0 where there is none.
  const float doubled = length(mean.xy);
  const float cosine = (doubled > 1e-6f) ? mean.x / doubled : 1.f;
  const float2 along = float2(sqrt(max(0.5f + (0.5f * cosine), 0.f)), sqrt(max(0.5f - (0.5f * cosine), 0.f)) * ((mean.y < 0.f) ? -1.f : 1.f)) / size;
  const float3 way = (triangles[place.number].along_u * along.x) + (triangles[place.number].along_v * along.y);
  return float4(way / max(length(way), 1e-12f), mean.z);
}

// Half this place's painted way, half the way kept before [OURS OP-319: half and half keeps half of the kinks of real hair].
float3 Kept(float3 painted, float3 before) { return normalize(((dot(painted, before) < 0.f) ? -painted : painted) + before); }

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint strand = id.x;
  if (strand >= HAIR_STRANDS) return;

  // The seed: by area over the triangles that may grow, thrown again when it falls into a hole.
  uint triangle_count;
  uint stride;
  triangles.GetDimensions(triangle_count, stride);
  Place seed = {0u, float3(1.f, 0.f, 0.f)};
  uint throws = 0u;
  bool on_hair = false;
  while (!on_hair && throws < HAIR_THROWS) {
    const uint3 random = HairRandom(strand, throws);
    const uint area = min(random.x, 0xFFFFFFFEu);
    uint low = 0u;
    uint high = triangle_count - 1u;
    while (low < high) {
      const uint middle = (low + high) >> 1u;
      if (triangles[middle].area_end > area) {
        high = middle;
      } else {
        low = middle + 1u;
      }
    }
    const float2 shares = HairShares(random).yz;
    seed.number = low;
    seed.weights = float3(min(shares.x, shares.y), abs(shares.x - shares.y), 1.f - max(shares.x, shares.y));
    ++throws;
    on_hair = IsHair(seed);
  }

  const float3 own = HairShares(HairRandom(strand, HAIR_THROWS));
  const float step_length = strand_length * (0.55f + (0.9f * own.x)) / float(HAIR_STEPS);
  uint2 way[HAIR_STEPS + 1u];  // the seed in the middle
  way[STEPS_A_WAY] = uint2(seed.number | (uint(round(seed.weights.y * 65535.f)) << 16u), uint(round(seed.weights.z * 65535.f)));
  uint walked[2] = {0u, 0u};
  const float4 painted_seed = Painted(seed);
  for (uint side = 0u; side < 2u && on_hair; ++side) {
    Place here = seed;
    float4 painted = painted_seed;
    float3 kept = (side == 0u) ? painted_seed.xyz : -painted_seed.xyz;
    for (uint number = 1u; number <= STEPS_A_WAY; ++number) {
      const float3 step_kept = Kept(painted.xyz, kept);
      Place now = here;
      float3 way_now = step_kept;
      float left = step_length;
      bool gone = false;
      for (uint crossed = 0u; crossed < TRIANGLES_A_STEP; ++crossed) {
        const float3 face = normalize(cross(triangles[now.number].along_u, triangles[now.number].along_v));
        float3 flat = way_now - (face * dot(face, way_now));
        flat *= left / max(length(flat), 1e-9f);
        const float2 grown = float2(dot(triangles[now.number].weight_1, flat), dot(triangles[now.number].weight_2, flat));
        const float3 growth = float3(-grown.x - grown.y, grown);
        float share = 1.f;
        uint edge = 3u;  // the corner opposite to the edge it reaches first
        [unroll]
        for (uint corner = 0u; corner < 3u; ++corner) {
          const float reached = (growth[corner] < 0.f) ? max(-now.weights[corner] / growth[corner], 0.f) : 1.f;
          if (reached < share) {
            share = reached;
            edge = corner;
          }
        }
        now.weights += growth * share;
        if (edge == 3u) break;
        left *= 1.f - share;
        const uint next = triangles[now.number].next[edge];
        if (next == HAIR_NO_NEIGHBOUR) {
          gone = true;
          break;
        }
        float3 weights = 0.f;
        weights[(next >> 16u) & 3u] = max(now.weights[(edge + 1u) % 3u], 0.f);
        weights[(next >> 18u) & 3u] = max(now.weights[(edge + 2u) % 3u], 0.f);
        now.number = next & 0xFFFFu;
        now.weights = weights / max(weights.x + weights.y + weights.z, 1e-9f);
        way_now = Kept(Painted(now).xyz, step_kept);
      }
      now.weights = saturate(now.weights);
      now.weights /= now.weights.x + now.weights.y + now.weights.z;
      const float4 painted_now = Painted(now);
      // The step that would leave the hair is not made.
      if (gone || !IsHair(now) || painted_now.w < LEAST_SURE) break;
      here = now;
      painted = painted_now;
      kept = step_kept;
      walked[side] = number;
      way[(side == 0u) ? STEPS_A_WAY + number : STEPS_A_WAY - number] =
          uint2(here.number | (uint(round(here.weights.y * 65535.f)) << 16u), uint(round(here.weights.z * 65535.f)));
    }
  }

  const uint steps = walked[0] + walked[1];
  float covered = 0.f;
  float3 before = 0.f;
  for (uint place = 0u; place < HAIR_POINTS; ++place) {
    // The step nearest to its share of the way: never half way between two, HAIR_PIECES is odd.
    uint2 stored = way[STEPS_A_WAY - walked[1] + (((2u * steps * place) + HAIR_PIECES) / (2u * HAIR_PIECES))];
    if (place == 0u) stored.y |= uint(round(own.y * 65535.f)) << 16u;
    if (place == 1u) stored.y |= uint(round(float(steps) * (65535.f / float(HAIR_STEPS)))) << 16u;
    walk[(strand * HAIR_POINTS) + place] = stored;
    const HairWalked read = HairUnpack(stored);
    const float3 now = (corners[read.corner].place * read.weights.x) + (corners[read.corner + 1u].place * read.weights.y)
                       + (corners[read.corner + 2u].place * read.weights.z);
    if (place != 0u) covered += distance(before, now) * (0.5f * (HairThinness(place - 1u) + HairThinness(place)));
    before = now;
  }
  const uint block = strand / HAIR_BLOCK;
  InterlockedAdd(blocks[block].throws, throws);
  InterlockedAdd(blocks[block].hits, on_hair ? 1u : 0u);
  InterlockedAdd(blocks[block].micrometres, uint(round(covered * 1e6f)));
}
