/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_LIGHT_BOUNCE_HISTORY_HLSLI_
#define SRC_GAMES_TWATTILA_LIGHT_BOUNCE_HISTORY_HLSLI_

// Light Bounce (Experimental): the last frame's trace output (t41: the bounce, alpha its distance from the camera) at a
// view-space position, for the trace's history and the prepare's Multi-Bounce: bilinear from the 4 texels around where
// it was, each only if it held the same surface (its distance from the camera then, within a few %: else something moved
// in front or out). Alpha: the weight of the texels that did (0: none). With `directional` (Directional Light Bounce)
// its (g, w) and zonal amplitude too (t58-t59, bitmask_sh.hlsli), with the same weights. The includer's
// light_bounce.hlsli defines BouncePrevious first.
#include "./light_bounce.h"

Texture2D<float4> t_history : register(t41);
Texture2D<float4> t_history_sh : register(t58);
Texture2D<float> t_history_zonal : register(t59);

#if defined(BOUNCE_OWN_MOTION)
// BOUNCE_OWN_MOTION (the entries that define it first): where the texel was comes from its thing's own motion where that is known
// (BounceOwnMotion), else from the camera's; and "the same surface" is NVIDIA's test, NRD's, by the distance from the camera, the facing and the
// last frame's normal [NV: NRD REBLUR_TemporalAccumulation.cs.hlsl:171-265, Common.hlsli:271, :356, :605]. NRD's depth is the view depth, ours
// the distance, both sides of the comparison alike.
Texture2D<float2> t_history_normal : register(t60);  // the last frame's world normals (BouncePackedNormal), as its texels' alpha

float2 BouncePackedNormal(float3 normal) {
  float2 octahedron = normal.xy / (abs(normal.x) + abs(normal.y) + abs(normal.z));
  if (normal.z < 0.f) octahedron = (1.f - abs(octahedron.yx)) * ((octahedron >= 0.f) ? 1.f : -1.f);
  return saturate(octahedron * 0.5f + 0.5f);
}

float3 BounceUnpackedNormal(float2 packed) {
  const float2 octahedron = packed * 2.f - 1.f;
  float3 normal = float3(octahedron, 1.f - abs(octahedron.x) - abs(octahedron.y));
  normal.xy += (normal.xy >= 0.f) ? -saturate(-normal.z) : saturate(-normal.z);
  return normalize(normal);
}

// The mean of the texel's and its left, upper and upper left neighbours' normals, not normalized [NV: NRD :87-107 Navg, "needs to be
// unnormalized", :197 "yes, Navg"]. `NORMAL_AT(texel)`: the pass's own.
#define BOUNCE_MEAN_NORMAL(NORMAL_AT, texel)                                                                   \
  (0.25f * (NORMAL_AT(texel) + NORMAL_AT(max((texel) - int2(1, 0), 0)) + NORMAL_AT(max((texel) - int2(0, 1), 0)) \
            + NORMAL_AT(max((texel) - int2(1, 1), 0))))

// The last frame's 4 texels around where this one was: bilinear, each only where it held the same surface.
struct BounceTaps {
  int2 base;
  float4 weights;  // of base + (0, 0), (1, 0), (0, 1), (1, 1)
  float sum;       // 0: none
};

// `pixel`, `depth`: the full-size pixel the texel's geometry is of and its depth buffer value; `position`, `normal`, `mean_normal`: in
// view space. Plants (BouncePlant), whose texels are of another blade each frame, take NRD's test for strands (:225-239; its sample's 0.1,
// NRDSample.cpp:3477).
BounceTaps BounceTapsAt(int2 pixel, float depth, float3 position, float3 normal, float3 mean_normal) {
  const float3 previous = BouncePrevious(position);
  float2 place = previous.xy;
  float2 motion;
  // The motion holds no change of the distance (OP-257): `previous.z` stays the camera's, as NRD fills it in for a motion in two
  // dimensions (:125-126).
  if (BounceOwnMotion(pixel, depth, motion)) place = float2(pixel) + 0.5f + motion + float2(LB.jitter_change_x, LB.jitter_change_y);

  const float distance = length(position);
  const float2 viewport = BounceViewportSize();
  // How far the camera's own step moves the point on the screen, in texels: against a point so far along the same ray that the step no
  // longer moves it (NRD's ComputeParallaxInPixels; its second form, "both produce same results", left out).
  const float parallax = length(BouncePrevious(position * 1e4f).xy - previous.xy) / LB.scale;
  const float facing = lerp(abs(dot(normal, position)) / distance, 1.f, saturate(parallax / 30.f));
  const float slack = (1.f + LB.jitter_delta) * LB.scale / viewport.y;
  float share = 0.01f + slack;
  if (BouncePlant(pixel)) {
    const float moved = saturate(parallax);
    share = lerp(0.25f, 0.1f + slack, moved * moved * (3.f - 2.f * moved));
  }
  // The view's height (its shorter side) at the point's distance x the share, more where the surface is seen at a flat angle.
  const float tolerance = min(viewport.x, viewport.y) / BouncePixelsPerMetre(distance) * saturate(share / max(0.05f, facing));
  // Within 89 degrees; while the camera hardly moves, a quarter less of the cosine (its pattern of jitter meets other bumps).
  const float least_cosine = 0.017452406f - 0.25f * saturate(1.f - parallax / 0.25f);
  const float3 world_normal = BounceWorldDirection(mean_normal);

  const float2 coordinate = (place - 0.5f) / LB.scale;
  const int2 base = int2(floor(coordinate));
  const float2 blend = coordinate - base;
  BounceTaps taps;
  taps.base = base;
  taps.weights = 0.f;
  [unroll]
  for (uint index = 0u; index < 4u; ++index) {
    const int2 tap = int2(index & 1u, index >> 1);
    const int3 texel = int3(base + tap, 0);
    const float last_distance = t_history.Load(texel).a;
    const float2 weights = (tap == 1) ? blend : (1.f - blend);
    const bool same = last_distance > 0.f && abs(last_distance - previous.z) <= tolerance
                      && dot(BounceUnpackedNormal(t_history_normal.Load(texel)), world_normal) > least_cosine;
    taps.weights[index] = same ? (weights.x * weights.y) : 0.f;
  }
  taps.sum = dot(taps.weights, 1.f);
  return taps;
}

// The bounce there; alpha: the weight of the texels that held the same surface (0: none).
float4 BounceHistory(BounceTaps taps, bool directional, out float4 sh, out float zonal) {
  float3 sum = 0.f;
  float4 sh_sum = 0.f;
  float zonal_sum = 0.f;
  [unroll]
  for (uint index = 0u; index < 4u; ++index) {
    const int3 texel = int3(taps.base + int2(index & 1u, index >> 1), 0);
    sum += t_history.Load(texel).rgb * taps.weights[index];
    [branch]
    if (directional) {
      sh_sum += t_history_sh.Load(texel) * taps.weights[index];
      zonal_sum += t_history_zonal.Load(texel) * taps.weights[index];
    }
  }
  sh = (taps.sum > 0.f) ? sh_sum / taps.sum : 0.f;
  zonal = (taps.sum > 0.f) ? zonal_sum / taps.sum : 0.f;
  return (taps.sum > 0.f) ? float4(sum / taps.sum, taps.sum) : 0.f;
}
#else
float4 BounceHistory(float3 view_position, bool directional, out float4 sh, out float zonal) {
  const float3 previous = BouncePrevious(view_position);
  const float2 coordinate = (previous.xy - 0.5f) / LB.scale;
  const int2 base = int2(floor(coordinate));
  const float2 blend = coordinate - base;
  // [OURS: 3% and 2% more a render pixel of the texel's size: a distance test that grows with the texel, whose surface
  // spans more depth; SVGF also tests the last frame's normal, which is not kept.]
  const float tolerance = (0.02999902f + 0.02f * LB.scale) * previous.z;
  float4 sum = 0.f;
  // Summed apart and written once at the end: the out parameters updated in the loop moved Tales of Arise's prepare
  // code with the row compiled out (light_bounce.h).
  float4 sh_sum = 0.f;
  float zonal_sum = 0.f;
  [unroll]
  for (int y = 0; y <= 1; ++y) {
    [unroll]
    for (int x = 0; x <= 1; ++x) {
      const float4 history = t_history.Load(int3(base + int2(x, y), 0));
      const float2 weights = (int2(x, y) == 1) ? blend : (1.f - blend);
      const bool same = abs(history.a - previous.z) < tolerance;
      sum += float4(history.rgb, 1.f) * (same ? (weights.x * weights.y) : 0.f);
      [branch]
      if (directional && same) {
        sh_sum += t_history_sh.Load(int3(base + int2(x, y), 0)) * (weights.x * weights.y);
        zonal_sum += t_history_zonal.Load(int3(base + int2(x, y), 0)) * (weights.x * weights.y);
      }
    }
  }
  sh = (sum.a > 0.f) ? sh_sum / sum.a : 0.f;
  zonal = (sum.a > 0.f) ? zonal_sum / sum.a : 0.f;
  return (sum.a > 0.f) ? float4(sum.rgb / sum.a, sum.a) : 0.f;
}

float4 BounceHistory(float3 view_position) {
  float4 sh;
  float zonal;
  return BounceHistory(view_position, false, sh, zonal);
}
#endif

#endif  // SRC_GAMES_TWATTILA_LIGHT_BOUNCE_HISTORY_HLSLI_
