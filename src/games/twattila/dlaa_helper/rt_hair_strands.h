/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Real strands from a game's own hair mesh (R-2955, R-2953): what the maker's shaders and rt_hair_strands.hpp share.
// Once a texture: rt_hair_direction.cs_6_5.hlsl reads the painted strands' direction. Once a mesh: rt_hair_strands.hpp
// MakeHairMesh, then rt_hair_walk.cs_6_5.hlsl walks HAIR_STRANDS strands over it, then HairCount says how many are kept and how wide
// they are (the first ones: every strand's random numbers come from its own number alone). Each time the corners move:
// rt_hair_points.cs_6_5.hlsl. Before a ray structure's build: rt_hair_triangles.cs_6_5.hlsl. At a hit: rt_hair_hit.hlsli.
// Lengths are metres.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_HAIR_STRANDS_H_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_HAIR_STRANDS_H_

#if defined(__cplusplus)
#include <array>
#include <cstdint>

namespace twattila::dlaa_helper {
#define RT_HAIR_UINT  inline constexpr uint32_t
#define RT_HAIR_FLOAT inline constexpr float
#define RT_HAIR_NUMBER uint32_t
#define RT_HAIR_VECTOR(count) std::array<float, count>
#else
#define RT_HAIR_UINT  static const uint
#define RT_HAIR_FLOAT static const float
#define RT_HAIR_NUMBER uint
#define RT_HAIR_VECTOR(count) vector<float, count>
#endif

RT_HAIR_UINT HAIR_STRANDS = 131072u;        // walked for every mesh, always: which are kept is known afterwards
RT_HAIR_UINT HAIR_BLOCK = 1024u;            // the walk's sums are one a block of so many strands
RT_HAIR_UINT HAIR_POINTS = 16u;             // stored places of a strand
RT_HAIR_UINT HAIR_PIECES = HAIR_POINTS - 1u;  // the straight pieces between them
RT_HAIR_UINT HAIR_STEPS = 120u;             // of a walk, half of them each way from the seed: eight a piece
RT_HAIR_UINT HAIR_MOST_TRIANGLES = 65535u;  // a walk's place has 16 bits for its triangle
RT_HAIR_UINT HAIR_LEAST_TEXELS = 256u;      // the longer side of a texture that serves: a smaller one has no strands to read
RT_HAIR_UINT HAIR_DIRECTION_STEPS = 38u;    // the dispatches that read a texture's direction
RT_HAIR_UINT HAIR_NO_NEIGHBOUR = 0xFFFFFFFFu;
RT_HAIR_UINT HAIR_PIECE_CORNERS = 12u;      // two crossed strips, four triangles
RT_HAIR_FLOAT HAIR_FULL_COVER = 3.f;        // covered area / hair area: e^-3 = 5 % stays bare
RT_HAIR_FLOAT HAIR_LEAST_WIDTH = 0.08e-3f;
// A strip's half width and the radius at a hit, for a bare radius of 1: 1 / (sin(pi / 4) / (pi / 4)), the light two crossed
// strips lose against a round strand [NV: RTXCR-Geometry-Library CurveTessellation.h, radiusData].
RT_HAIR_FLOAT HAIR_STORED_RADIUS = 1.11072073f;

// A corner of the game's triangles, three a triangle, in the triangles' order.
struct HairCorner {
  RT_HAIR_VECTOR(3) place;
  RT_HAIR_VECTOR(2) texture_place;
  RT_HAIR_VECTOR(3) normal;  // off the sheet, on the side it is seen from; where the game's lie along the sheet (crests): the triangle's own
};

// A triangle of the mesh as the walk needs it. One that may not grow or serves nothing has no share of the area and no neighbours.
struct HairTriangle {
  RT_HAIR_VECTOR(3) along_u;  // the way in space over the texture's whole width, and its height
  RT_HAIR_VECTOR(3) along_v;
  RT_HAIR_VECTOR(3) weight_1;  // how corner 1's weight, and corner 2's, grow over a metre: in the triangle's plane
  RT_HAIR_VECTOR(3) weight_2;
  RT_HAIR_VECTOR(2) texture_places[3];
  // Over the edge that lies opposite to each corner: the triangle there (16 bits), then for the edge's two corners (the next one
  // after this corner first) their numbers there, two bits each.
  RT_HAIR_NUMBER next[3];
  RT_HAIR_NUMBER area_end;  // the share of the area up to and with this triangle, of 0xFFFFFFFF: the seeds' table
};

// What a block of HAIR_BLOCK strands adds up while it walks; 0 before the dispatch.
struct HairBlock {
  RT_HAIR_NUMBER throws;       // seeds thrown
  RT_HAIR_NUMBER hits;         // of them on hair
  RT_HAIR_NUMBER micrometres;  // length x thinness of its strands: x their width is the area they cover
};

// A mesh's part of the kept strands' buffers and of the corners, for rt_hair_hit.hlsli.
struct HairMeshStart {
  RT_HAIR_NUMBER first_strand;
  RT_HAIR_NUMBER first_corner;
};

#if defined(__cplusplus)
static_assert(sizeof(HairCorner) == 32 && sizeof(HairTriangle) == 88 && sizeof(HairBlock) == 12 && sizeof(HairMeshStart) == 8);
}  // namespace twattila::dlaa_helper
#else
static const uint HAIR_THROWS = 9u;  // of a seed: once, and up to eight times again
static const float HAIR_TAU = 6.28318531f;

// Three numbers of a strand; `draw` below HAIR_THROWS are its seeds' [PUB: pcg3d, Jarzynski + Olano, "Hash Functions for GPU
// Rendering", JCGT 9 (3), 2020]. Draw HAIR_THROWS: its length, its height, its waves.
uint3 HairRandom(uint strand, uint draw) {
  uint3 value = uint3(strand, draw, 0u) * 1664525u + 1013904223u;
  value.x += value.y * value.z;
  value.y += value.z * value.x;
  value.z += value.x * value.y;
  value ^= value >> 16u;
  value.x += value.y * value.z;
  value.y += value.z * value.x;
  value.z += value.x * value.y;
  return value;
}

float3 HairShares(uint3 random) { return float3(random >> 8u) * (1.f / 16777216.f); }  // in [0, 1)

// A stored place of a walk: the triangle and corner 1's weight, corner 2's weight and the strand's word. The words: place 0 has
// the strand's random height, place 1 the share of its length that was really walked, both of 65535.
struct HairWalked {
  uint corner;  // the triangle's first of three
  float3 weights;
  float word;
};
HairWalked HairUnpack(uint2 stored) {
  HairWalked walked;
  walked.corner = (stored.x & 0xFFFFu) * 3u;
  walked.weights.yz = float2(stored.x >> 16u, stored.y & 0xFFFFu) / 65535.f;
  walked.weights.x = max(1.f - walked.weights.y - walked.weights.z, 0.f);
  walked.word = float(stored.y >> 16u) / 65535.f;
  return walked;
}

// The share of its width a strand has at a stored place: thin at both ends [OURS OP-320: down to 0.3 over 15 % of its length].
float HairThinness(uint place) { return 0.3f + (0.7f * min(1.f, float(min(place, HAIR_PIECES - place)) / (0.15f * float(HAIR_PIECES)))); }
#endif

#undef RT_HAIR_UINT
#undef RT_HAIR_FLOAT
#undef RT_HAIR_NUMBER
#undef RT_HAIR_VECTOR

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_HAIR_STRANDS_H_
