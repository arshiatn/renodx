/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The strands where the mesh's corners are now (R-2955, R-2953), a strand a thread, each time they move: the walk's places on the
// triangles, rounded off, then lifted off the sheet by a height of the strand's own [PUB: TressFX, GenerateFollowHairs' random
// offset], 0 at both ends [OURS OP-319: the arch and its two waves; three passes to round off]. Dispatch a mesh's kept strands / 64
// groups, rounded up.

#include "rt_hair_strands.h"

StructuredBuffer<uint2> walk : register(t0);          // rt_hair_walk.cs_6_5.hlsl's first strands of each mesh, one mesh after the other
StructuredBuffer<HairCorner> corners : register(t1);  // in the space the strands shall stand in
RWStructuredBuffer<float4> points : register(u0);     // HAIR_POINTS a strand: place, radius

cbuffer Dispatch : register(b0) {
  uint strands;       // the mesh's kept ones
  uint first_strand;  // of them in `walk` and `points`
  uint first_corner;  // of the mesh in `corners`
  float width;        // rt_hair_strands.hpp HairCount's
  float height;       // of the highest strand over the sheet
};

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint strand = id.x;
  if (strand >= strands) return;
  const uint first = (first_strand + strand) * HAIR_POINTS;
  float3 places[HAIR_POINTS];
  float3 ups[HAIR_POINTS];
  float own_height = 0.f;
  float walked_share = 0.f;
  uint place;
  for (place = 0u; place < HAIR_POINTS; ++place) {
    const HairWalked stored = HairUnpack(walk[first + place]);
    const HairCorner a = corners[first_corner + stored.corner];
    const HairCorner b = corners[first_corner + stored.corner + 1u];
    const HairCorner c = corners[first_corner + stored.corner + 2u];
    places[place] = (a.place * stored.weights.x) + (b.place * stored.weights.y) + (c.place * stored.weights.z);
    const float3 up = (a.normal * stored.weights.x) + (b.normal * stored.weights.y) + (c.normal * stored.weights.z);
    ups[place] = up / max(length(up), 1e-6f);
    if (place == 0u) own_height = stored.word;
    if (place == 1u) walked_share = stored.word;
  }

  // Three light passes round off what the flat triangles left; the ends stay.
  [unroll]
  for (uint time = 0u; time < 3u; ++time) {
    float3 before = places[0];
    for (place = 1u; place < HAIR_PIECES; ++place) {
      const float3 here = places[place];
      places[place] = (0.25f * before) + (0.5f * here) + (0.25f * places[place + 1u]);
      before = here;
    }
  }

  // A strand that was cut short of half its length lies lower.
  const float lift = height * min(1.f, 2.f * walked_share);
  const float waves = HairShares(HairRandom(strand, HAIR_THROWS)).z * HAIR_TAU;
  for (place = 0u; place < HAIR_POINTS; ++place) {
    const float share = float(place) / float(HAIR_PIECES);
    const float arch = max(sin(0.5f * HAIR_TAU * share), 0.f);  // sin(pi) is a little under 0
    const float3 side = cross(ups[place], places[min(place + 1u, HAIR_PIECES)] - places[max(place, 1u) - 1u]);
    const float upwards = (own_height * sqrt(arch)) + (0.12f * arch * sin(waves + (9.f * share)));
    const float sideways = 0.15f * arch * sin((2.f * waves) + (7.f * share));
    points[first + place] = float4(places[place] + (lift * ((ups[place] * upwards) + (side * (sideways / max(length(side), 1e-9f))))),
                                   0.5f * width * HairThinness(place));
  }
}
