/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_BITMASK_SH_HLSLI_
#define SRC_GAMES_TWATTILA_BITMASK_SH_HLSLI_

// Directional light from the visibility bitmask (Directional Light Bounce, Experimental; light_bounce.hpp): a texel's
// light as its exact value Y0 at the trace normal n0 (the bounce itself) and how it changes with the normal, so each
// pixel of a lower-resolution trace gets its own normal map's shading back (shg_ design Rev 1.1, 3.1):
//   Y(n) = Y0 - w + g.n + A (3 (n.a)^2 - 1),  a = g / |g|,  w = g.n0 + A (3 (n0.a)^2 - 1)  (so Y(n0) = Y0),
// stored as (g, w) and A beside the bounce: linear, so every filter blends them with the bounce's weights. From the
// trace's L1 moments (Ramamoorthi and Hanrahan 2001), integrated exactly over the sectors of its slice that each sample's light
// lands in (GTAO's slice form), ZH3's hallucinated zonal L2 along the light's axis (Roughton, Sloan, Silvennoinen, Iwanicki, Shirley,
// "ZH3: Quadratic Zonal Harmonics", I3D 2024; its curve refitted over the hemisphere) and the least-squares step of
// Roughton, Sloan, Silvennoinen and Shirley's "Hemispherical Lighting Insights" (ATVI-TR-24-01, 2024) for its residual at
// n0. Luminance only (the colour stays the bounce's): NRD's YCoCg Y. Units F = E / pi (what the bounce holds). No
// textures and no constant buffers: FXC SM5 and DXC SM6.5 (the helper) compile it.

#include "./stored_float.hlsli"

static const float3 BITMASK_SH_LUMINANCE = float3(0.25f, 0.5f, 0.25f);
static const float BITMASK_SH_HALF_PI = 1.57079633f;
// ZH3's zonal share f02 / f0 = b0 + b1 p + b2 p^2 over p = |f1| / f0, fitted on hemisphere light fields with its zero at
// a uniform sky's p = sqrt(3) / 2, where L1 is exact (shg_ S0 12.1: exact there, held-out fields .054 at 30 degrees).
static const float3 BITMASK_SH_ZONAL_CURVE = float3(-1.052823f, 0.518202f, 0.805396f);

// The stored form: (g, w) and the zonal amplitude A, each as fp16 holds it.
struct BitmaskShLight {
  float3 g;
  float w;
  float zonal;
};

// The trace normal of a block of pixels: the mean of the normals on the top-left pixel's surface (within about 20
// degrees of its plane, the apply's test) within 60 degrees of its own (a leaf's front and back in one block: the
// top-left's side alone). Zero-initialized, then each pixel (the top-left first), then BitmaskShBlockNormal (shg_ S0 11.3:
// blocks across an edge .278 -> .026).
struct BitmaskShBlock {
  float3 origin;
  float3 top_left;
  float3 sum;
  float count;
};

void BitmaskShBlockAdd(inout BitmaskShBlock block, float3 position, float3 normal) {
  if (block.count == 0.f) {
    block.origin = position;
    block.top_left = normal;
  }
  const float3 offset = position - block.origin;
  if (abs(dot(offset, block.top_left)) <= 0.35f * length(offset) && dot(normal, block.top_left) >= 0.5f) {
    block.sum += normal;
    block.count += 1.f;
  }
}

float3 BitmaskShBlockNormal(BitmaskShBlock block) {
  const float sum_length = length(block.sum);
  return (sum_length >= 0.5f * block.count) ? (block.sum / sum_length) : block.top_left;
}

// The angle below which `share` (0-1) of a slice's cosine-weighted width lies, in the hemisphere around the projected normal at
// `normal_angle` from the view vector (bitmask.hlsli BitmaskCosineShare's inverse: where a sector's edge stands). Angles t from the
// view vector, positive toward the slice direction. Newton's method from the exact angle for a normal along the view vector, on
// the share between the view vector and t, which grows by |sin t| cos(t - normal_angle): three steps, 3% of a sector off at most.
float BitmaskShEdgeAngle(float share, float normal_angle) {
  float sin_normal;
  float cos_normal;
  sincos(normal_angle, sin_normal, cos_normal);
  const float width = cos_normal + normal_angle * sin_normal;
  const float below = 0.5f * (cos_normal + (normal_angle - BITMASK_SH_HALF_PI) * sin_normal);  // on the view vector's negative side
  const float signed_share = share * width - below;
  const float side = (signed_share >= 0.f) ? 1.f : -1.f;
  const float end = normal_angle + side * BITMASK_SH_HALF_PI;
  const float most = (signed_share >= 0.f) ? (width - below) : below;
  float angle = end * acos(1.f - 2.f * saturate(abs(signed_share) / max(most, 1e-6f))) / (2.f * BITMASK_SH_HALF_PI);
  [unroll]
  for (int step = 0; step < 3; ++step) {
    const float miss = 0.5f * angle * sin_normal - 0.25f * (cos(2.f * angle - normal_angle) - cos_normal) - abs(signed_share);
    const float slope = side * max(side * sin(angle) * cos(angle - normal_angle), 1e-3f);
    angle = clamp(angle - miss / slope, min(end, 0.f), max(end, 0.f));
  }
  return angle;
}

// The integrals of (cos t |sin t|, sin t |sin t|, |sin t|) from the view vector to `angle` in a slice; w(t) = cos t v + sin t d
// (v the view vector, d the slice direction). Their difference between two angles, x the light between them and 1 / (2 W) of the
// slice (W: its cosine-weighted width, its pdf x pi): the first two are its c1 along v and d, half the third its c0.
float3 BitmaskShIntegral(float angle) {
  float sine;
  float cosine;
  sincos(angle, sine, cosine);
  return sign(angle) * float3(0.5f * sine * sine, 0.5f * (angle - sine * cosine), 1.f - cosine);
}

// The stored form pinned at `normal` (w rewritten there: Y(normal) = Y0 whatever was blended in), g and A as fp16 holds
// them (rvs_ N5): to the nearest, so a history of them does not sink (stored_float.hlsli).
BitmaskShLight BitmaskShPinned(float3 g, float zonal, float3 normal) {
  BitmaskShLight light;
  const float4 stored = NearestHalf(float4(g, zonal));
  light.g = stored.xyz;
  light.zonal = stored.w;
  const float g_squared = dot(light.g, light.g);
  const float axis_cosine = (g_squared > 0.f) ? dot(normal, light.g) * rsqrt(g_squared) : 0.f;
  light.w = dot(light.g, normal) + light.zonal * (3.f * axis_cosine * axis_cosine - 1.f);
  return light;
}

// A texel's stored form from its exact light `y0` at `normal` and its moments c0, c1 (the trace's): ZH3's zonal
// amplitude from c0 and |c1|, then with `memo` the memo's step g = c1 + 1.5 delta n0 for ZH3's residual delta at n0
// (else ZH3 alone, g = c1: S2's A/B).
BitmaskShLight BitmaskShFromMoments(float y0, float c0, float3 c1, float3 normal, bool memo) {
  const float c1_length = length(c1);
  // p = |f1| / f0 = sqrt(3) / 2 |c1| / c0; A = Y20 f02 / 4 = sqrt(5) / 8 c0 (b0 + b1 p + b2 p^2).
  const float p = 0.866025404f * c1_length / max(c0, 1e-12f);
  const float zonal = 0.279508497f * c0 * (BITMASK_SH_ZONAL_CURVE.x + p * (BITMASK_SH_ZONAL_CURVE.y + p * BITMASK_SH_ZONAL_CURVE.z));
  float3 g = c1;
  [branch]
  if (memo) {
    const float axis_cosine = (c1_length > 0.f) ? dot(normal, c1) / c1_length : 0.f;
    g += 1.5f * (y0 - (c0 + dot(c1, normal) + zonal * (3.f * axis_cosine * axis_cosine - 1.f))) * normal;
  }
  return BitmaskShPinned(g, zonal, normal);
}

// Y at `normal` from a texel's (or a blend of texels') light `y0` and stored (g, w) and zonal amplitude.
float BitmaskShEvaluate(float y0, float4 g_w, float zonal, float3 normal) {
  const float g_squared = dot(g_w.xyz, g_w.xyz);
  const float axis_cosine = (g_squared > 0.f) ? dot(normal, g_w.xyz) * rsqrt(g_squared) : 0.f;
  return y0 - g_w.w + dot(g_w.xyz, normal) + zonal * (3.f * axis_cosine * axis_cosine - 1.f);
}

#endif  // SRC_GAMES_TWATTILA_BITMASK_SH_HLSLI_
