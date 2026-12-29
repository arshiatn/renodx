/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What rays find through a top level (scratch.hpp, card.cpp's bars `rays` and `ordr`). Three rays an instance of the list, aimed near its
// triangle's three corners: where they hit says its place and its turn; then a comb of level rays along x and along z over the
// whole ground, closer together than the narrowest triangle looks from one of the two sides: it meets an instance nobody listed.
// Each ray is asked three times: its nearest hit as the helper's rays ask, by the instance's group (mask) and its own flags; whether anything stands
// in another group; and every hit on its way.

RaytracingAccelerationStructure scene : register(t0);
ByteAddressBuffer listed : register(t1);  // place_card.hpp Desc: three rows, record and mask, frame and flags, BLAS
RWByteAddressBuffer found : register(u0);  // scratch.hpp RayFinds
cbuffer Constants : register(b0) {
  uint instances;
  uint exchanged;  // planted fault: each ray's first two hits told in the other order
};

static const uint COMB_RAYS = 4096u;  // scratch.hpp
static const float COMB_STEP = 0.45f;  // m; a triangle is .7 m wide at COMB_HEIGHT, .49 m from the worse of the two sides
static const float COMB_HEIGHT = 0.3f;
static const float AIM_DISTANCE = 4.f;
static const float NEAR_ENOUGH = 0.002f;  // m: float32's step 900 m off is 6e-5
static const uint NOTHING = 0xFFFFFFFFu;
static const uint SOLID = 0x01u;  // rt_place.cs_6_5.hlsl SOLID_INSTANCE: every draw here has it, with CULL_DISABLE and FORCE_OPAQUE
static const uint MOST_HITS = 65536u;  // no loop without an end on the card

uint Mix(uint hash, uint value) {
  hash = (hash ^ value) * 0x9E3779B1u;
  return hash ^ (hash >> 15);
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint aimed = instances * 3u;
  if (id.x >= aimed + COMB_RAYS * 2u) return;
  RayDesc ray;
  ray.TMin = 0.f;
  ray.TMax = 4000.f;
  uint own = NOTHING;
  float2 corner = 0.f;
  float3x4 rows = 0.f;
  if (id.x < aimed) {
    own = id.x / 3u;
    const uint which = id.x % 3u;
    rows = float3x4(asfloat(listed.Load4(own * 64u)), asfloat(listed.Load4(own * 64u + 16u)), asfloat(listed.Load4(own * 64u + 32u)));
    corner = float2(which == 1u ? 0.9f : 0.05f, which == 2u ? 0.9f : 0.05f);
    // Never along the triangle, each of the three from another side.
    ray.Direction = normalize(mul((float3x3)rows, float3(0.4f * ((float)which - 1.f), -0.3f, (own & 1u) != 0u ? 1.f : -1.f)));
    ray.Origin = mul(rows, float4(corner, 0.f, 1.f)) - ray.Direction * AIM_DISTANCE;
  } else {
    const uint comb = id.x - aimed;
    const float aside = ((float)(comb % COMB_RAYS) - (float)(COMB_RAYS / 2u)) * COMB_STEP;
    const bool along_x = comb < COMB_RAYS;
    ray.Origin = (along_x ? float3(-2000.f, COMB_HEIGHT, aside) : float3(aside, COMB_HEIGHT, -2000.f));
    ray.Direction = (along_x ? float3(1.f, 0.f, 0.f) : float3(0.f, 0.f, 1.f));
  }

  // The side that the ray meets is culled and the opacity is left to the instance: without its CULL_DISABLE or its FORCE_OPAQUE nothing is hit.
  RayQuery<RAY_FLAG_NONE> nearest;
  nearest.TraceRayInline(scene, (own & 1u) != 0u ? RAY_FLAG_CULL_BACK_FACING_TRIANGLES : RAY_FLAG_CULL_FRONT_FACING_TRIANGLES, SOLID, ray);
  nearest.Proceed();
  uint4 hit = uint4(NOTHING, 0u, 0u, 0u);
  if (nearest.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
    hit = uint4(nearest.CommittedInstanceIndex(), asuint(nearest.CommittedRayT()), asuint(nearest.CommittedTriangleBarycentrics()));
  }

  RayQuery<RAY_FLAG_FORCE_NON_OPAQUE> every;
  every.TraceRayInline(scene, RAY_FLAG_NONE, 0xFFu, ray);
  uint hits = 0u;
  uint together = 0u;  // the hits in any order
  uint in_turn = 0u;   // the hits in the order in which they came
  uint held = 0u;
  bool found_own = false;
  while (hits < MOST_HITS && every.Proceed()) {
    if (every.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE) continue;
    const float distance = every.CandidateTriangleRayT();
    const float2 at = every.CandidateTriangleBarycentrics();
    uint hash = Mix(0u, every.CandidateInstanceIndex());
    hash = Mix(hash, every.CandidateInstanceID());
    hash = Mix(hash, every.CandidateInstanceContributionToHitGroupIndex());
    hash = Mix(hash, every.CandidateTriangleFrontFace() ? 1u : 0u);
    hash = Mix(hash, asuint(distance));
    hash = Mix(hash, asuint(at.x));
    hash = Mix(hash, asuint(at.y));
    together += hash;
    if (exchanged != 0u && hits == 0u) {
      held = hash;
    } else {
      in_turn = Mix(in_turn, hash);
      if (exchanged != 0u && hits == 1u) in_turn = Mix(in_turn, held);
    }
    ++hits;
    if (every.CandidateInstanceIndex() == own && abs(distance - AIM_DISTANCE) < NEAR_ENOUGH && all(abs(at - corner) < NEAR_ENOUGH)
        && every.CandidateInstanceID() == (listed.Load(own * 64u + 48u) & 0xFFFFFFu) && all(abs(every.CandidateObjectToWorld3x4() - rows) < NEAR_ENOUGH)) {
      found_own = true;
    }
  }
  if (exchanged != 0u && hits == 1u) in_turn = Mix(in_turn, held);

  // Must meet nothing: an instance in another group too, or in that alone.
  RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> other_group;
  other_group.TraceRayInline(scene, RAY_FLAG_NONE, 0xFFu & ~SOLID, ray);
  other_group.Proceed();
  if (other_group.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
    hit.x ^= 0x80000000u;
    found_own = false;
  }
  found.Store4(id.x * 32u, hit);
  found.Store4(id.x * 32u + 16u, uint4(hits, together, in_turn, found_own ? 1u : 0u));
}
