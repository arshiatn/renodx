/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The bounds of the ReSTIR PT module's identity test (tests only: rt_pt_bridge_lab.hlsl PT_LAB_IDENTITY; its own
// tests: test\tw_rt_pt, UNIT_IDENTITY): how far a path shifted onto its own surface may lie from the target and the
// Jacobian it was stored with (R-1947's bounds, designs\fable_r1947_1217.md version 2.1, sections 3, 3.1 and 4, their error
// scales as NVIDIA's start and hit point have them now). Every number here comes from the path's own geometry, never from
// the bridge's or the tracer's start functions: a bound taken from them would grow with a wrong start and see nothing.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_IDENTITY_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_IDENTITY_HLSLI_

static const float IDENTITY_PLAIN = 1.0e-5f;          // section 3: a path without a recorded segment
static const float IDENTITY_UNIT = 1.f / 1048576.f;  // 2^-20: the cosines' rounding

struct IdentityBound {
  float target;    // the shifted target's largest relative error
  float jacobian;  // the largest |Jacobian - 1|
};

float IdentityExtent(float3 position) { return max(abs(position.x), max(abs(position.y), abs(position.z))); }

// The error scale of a triangle's point: the larger of the point's coordinates and of the triangle's corners through the
// instance's 3 x 3 part, rounded up to its upper 16 bits.
// src: spec:rtxpt@303b408:Rtxpt/Shaders/PathTracerSurfaceBridgeDonut.hlsli:306-308; PathTracer/Surface/ShadingData.hlsli:47-51.
float IdentityErrorScale(float3 position, float3 corner0, float3 corner1, float3 corner2, float3x3 to_world) {
  const float scale = max(IdentityExtent(position), IdentityExtent(mul(abs(to_world), max(abs(corner0), max(abs(corner1), abs(corner2))))));
  return asfloat((asuint(scale) + 0xFFFFu) & 0xFFFF0000u);
}

// How far a segment's direction may turn (radians) by the rounding of its ends. `start_scale`: the error scale at the surface it
// leaves (NVIDIA's start lies 4 fp32 ulps of max(1/1024, scale) off it, spec:rtxpt@303b408:Rtxpt/Shaders/PathTracer/
// PathTracerHelpers.hlsli:27-32); `rounding_scale`: the size its two points are rounded at.
float IdentityTurn(float segment, float start_scale, float rounding_scale) {
  return IDENTITY_UNIT + 2.f * (max(1.f / 1024.f, start_scale) * (4.f / 8388608.f) + rounding_scale * (1.f / 4194304.f)) / segment;
}

// A path that reconnects across a segment recorded from a traced ray (IdentityTurn's scales).
IdentityBound IdentitySegmentBound(float segment, float cosine_receiver, float cosine_vertex, float start_scale, float rounding_scale) {
  const float eta = IdentityTurn(segment, start_scale, rounding_scale);
  IdentityBound bound;
  bound.target = IDENTITY_PLAIN + eta * (1.f + 1.f / cosine_receiver);
  bound.jacobian = IDENTITY_PLAIN + eta * (3.f + 1.f / cosine_vertex);
  return bound;
}

// A path that reconnects to the sky's vertex (section 3.1: its coordinates lie on a grid of 0.5 to 1 m).
IdentityBound IdentitySkyBound(float cosine_receiver) {
  IdentityBound bound;
  bound.target = IDENTITY_PLAIN + IDENTITY_UNIT / cosine_receiver;
  bound.jacobian = IDENTITY_PLAIN;
  return bound;
}

// Section 4: whether the shift's Jacobian is 0, or is not, for a reason. `ratios`: the footprint tests' values over their
// threshold (V1 and V4 fail at 1 and under, V2 over 1), those the shift made in `live`; `hard`: its pdf test failed or the
// vertex's cosine is 0. 0 a Jacobian that rightly is not 0; at most 1 a 0 that rounding explains (every failed test inside
// its window); more a 0 that it does not; 1000 a 0 without a failed test; 2000 a 0 by `hard`; 3000 none where a test failed.
float IdentityZeroReason(float jacobian, float3 ratios, bool3 live, bool hard, float cosine_receiver, float cosine_vertex, IdentityBound bound) {
  const bool3 failed = and(live, bool3(ratios.x <= 1.f, ratios.y > 1.f, ratios.z <= 1.f));
  const bool3 tie = and(live, abs(ratios - 1.f) <= (1.f + float3(1.f / cosine_vertex, 0.f, 0.f) + 1.f / cosine_receiver) * IDENTITY_UNIT);
  if (jacobian != 0.f) return (hard || any(and(failed, !tie))) ? 3000.f : 0.f;
  if (hard) return 2000.f;
  if (!any(or(failed, tie))) return 1000.f;
  const float3 distances = select(failed, abs(ratios - 1.f), 0.f);
  return max(distances.x, max(distances.y, distances.z)) / (2.f * (bound.jacobian + bound.target));
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_IDENTITY_HLSLI_
