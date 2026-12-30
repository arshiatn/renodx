/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The direct light of a texel's own surface and of a path's hit (rt_reference.hlsli RefSurfaceLight, RefEmitted) for tests.cpp's part 9:
// one cell a dispatch (`ref_a`, its numbers the defines CELL_NORMAL, CELL_FACE and CELL_REACH), `ref_b` draws a texel, each texel's sums
// in `texel_sums`: x the light (red), y the sun's visible share, z the capped rays, w the draws that are not finite.
// The driver (595.79) refuses these builds, E_OUTOFMEMORY from CreateComputePipelineState, while RefBlocked's loop here asks a flat soldier's box
// for the ray in the box's space, or where a rope's round body begins. No box and no rope stands in these cells: without the questions the light is the same.
#define MUTANT_ROPE_START
#include "rt_scene.hlsli"
#undef CARD_CANDIDATE
#define CARD_CANDIDATE(query)
#include "rt_reference.hlsli"

static const uint CELL_EDGE = 0u;     // a half plane before the sun, the texels side by side across its shadow's edge
static const uint CELL_SURFACE = 1u;  // one place: the sun alone
static const uint CELL_TORCH = 2u;    // the same place: the lights alone
static const uint CELL_HIT = 3u;      // a path's hit there, record 0's

RWStructuredBuffer<float4> texel_sums : register(u100);

[numthreads(8, 8, 1)]
void main(uint3 t : SV_DispatchThreadID) {
  if (t.x >= ref_f || t.y >= ref_g) return;
  const float3 normal = normalize(CELL_NORMAL);
  const float3 face = CELL_FACE;
  float3 place = 0.f;
  if (ref_a == CELL_EDGE) place.x = (((float)t.x + 0.5f) / (float)ref_f * 2.f - 1.f) * CELL_REACH;
  const float3 front = (ref_a == CELL_EDGE) ? place : LeavingOrigin(place, face, 2000.f);
  const float3 behind = (ref_a == CELL_EDGE) ? place : LeavingOrigin(place, -face, 2000.f);
  float4 sums = 0.f;
  uint overflow = 0u;
  [loop]
  for (uint draw = 0u; draw < ref_b; ++draw) {
    const float2 u = float2(RefRandom(t.xy, draw, 0u), RefRandom(t.xy, draw, 1u));
    float share = 0.f;
    float3 light;
    if (ref_a == CELL_HIT) {
      SurfacePoint hit;
      hit.position = place;
      hit.error_scale = 2000.f;
      hit.face_normal = face;
      light = RefEmitted(hit, normal, records[0].z >> 16, 1.f, false, u, overflow);  // the leaf's flags
    } else {
      light = RefSurfaceLight(front, behind, (ref_a == CELL_EDGE) ? 0.f : face, normal, normal, REF_NO_PRIMARY, ref_a != CELL_TORCH, ref_a == CELL_TORCH, u, share, overflow);
    }
    if (all(isfinite(light)) && isfinite(share)) {
      sums.xy += float2(light.r, share);
    } else {
      sums.w += 1.f;
    }
  }
  sums.z = (float)overflow;
  texel_sums[t.y * ref_f + t.x] = sums;
}
