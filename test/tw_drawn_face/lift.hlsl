/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smooth Shadow Edges' two formulas on the card (THE_FUNCTIONS as rays.hlsl's; NVIDIA's own function is cut from her file by tests.cpp).
#define select(condition, yes, no) ((condition) ? (yes) : (no))
#define vec3 float3
static uint smooth_edges;
#include "THE_FUNCTIONS"
float3 interpolateHitAttribute(float3 values[3], float3 weights) { return values[0] * weights.x + values[1] * weights.y + values[2] * weights.z; }
#include "HER_FUNCTION"

struct Ask {
  float3 corners[3];
  float3 normals[3];  // as a mesh has them: any length, none, no number
  float3 weights;
  float3 face;
  float3 toward;
  uint value;  // the row's
};
struct Answer {
  float3 lift;
  float share;
  float3 hers;
  float her_share;  // Cycles' rule; the row at NVIDIA: 1
};
StructuredBuffer<Ask> asks : register(t0);
RWStructuredBuffer<Answer> answers : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const Ask ask = asks[id.x];
  smooth_edges = ask.value;
  Answer answer;
  answer.lift = TerminatorLift(ask.corners, ask.normals, ask.weights, ask.face);
  // Hers with what its caller does before and after it (surface_interaction.slangh:489-521), but the two size limits: normals of length 1,
  // the triangle's where there is none, to the seen side, then laid along the blended one.
  float3 normals[3];
  [unroll]
  for (uint corner = 0u; corner < 3u; ++corner) {
    const float size = length(ask.normals[corner]);
    normals[corner] = (size > 1e-6f) ? (ask.normals[corner] / size) : ask.face;
    normals[corner] *= (dot(normals[corner], ask.face) >= 0.f) ? 1.f : -1.f;
  }
  const float3 blended = normalize(interpolateHitAttribute(normals, ask.weights));
  answer.hers = max(0.f, dot(calcShadowTerminatorOffset(ask.corners, normals, ask.weights, 0.f), blended)) * blended;
  // The share by a lift along the first corner's normal, whatever its length.
  const float3 along = ask.normals[0] * 0.01f;
  answer.share = LiftShare(along, ask.face, ask.toward);
  // Cycles' rule in its own order (kernel/light/sample.h shadow_ray_offset; NL: the painted side, NgL: the flat one), by the row's value. The painted
  // side from the same numbers as ours: float32's last digit of it is ten times as much in the share, past the bar.
  const float painted = dot(normalize(along), ask.toward);
  const float flat_one = dot(ask.face, ask.toward);
  static const float CUT_OFF = 0.1f;
  answer.her_share = 0.f;
  if (painted > 0.f) {
    if (ask.value == 2u) {
      answer.her_share = 1.f;
    } else if (painted < CUT_OFF) {
      answer.her_share = clamp(2.f - (flat_one + painted) / CUT_OFF, 0.f, 1.f);
    } else {
      answer.her_share = clamp(1.f - flat_one / CUT_OFF, 0.f, 1.f);
    }
  }
  answers[id.x] = answer;
}
