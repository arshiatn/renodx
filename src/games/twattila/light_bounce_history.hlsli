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

#if defined(BOUNCE_OWN_MOTION) || defined(LIGHT_BOUNCE_SHORT_HISTORY)
// The last frame's 4 texels around where this one was: bilinear, each only where it held the same surface.
struct BounceTaps {
  int2 base;
  float4 weights;  // of base + (0, 0), (1, 0), (0, 1), (1, 1)
  float sum;       // 0: none
#if defined(BOUNCE_OWN_MOTION)
  float4 placed;   // the same, asked of the distance alone (BounceLightTaps)
#endif
#if defined(LIGHT_BOUNCE_SHORT_HISTORY)
  float2 place;     // where it was, in the last frame's render pixels
  float2 blend;     // from `base`, in texels
  int2 last_texel;  // of the last frame's view
  bool whole;       // these four and the eight around them, the 4 x 4 without its corners, all held the same surface
#endif
};

#endif

#if defined(BOUNCE_OWN_MOTION)
// BOUNCE_OWN_MOTION (the entries that define it first): where the texel was comes from its thing's own motion where that is known
// (BounceOwnMotion), else from the camera's; and "the same surface" is NVIDIA's test, NRD's, by the distance from the camera, the facing, the
// last frame's normal and its material [NV: NRD REBLUR_TemporalAccumulation.cs.hlsl:171-292, Common.hlsli:248, :271, :324, :356, :605].
// NRD's depth is the view depth, ours the distance, both sides of the comparison alike.
// Of the last frame's texels, as t_history's: xy the world normal (BouncePackedNormal), w BounceMaterial / 3 [NV: NRD.hlsli
// NRD_FrontEnd_PackNormalAndRoughness, R10G10B10A2].
Texture2D<float4> t_history_surface : register(t60);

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

// A texel of t_history_surface: `normal` in view space, `material` BounceMaterial's.
float4 BouncePackedSurface(float3 normal, float material) {
  return float4(BouncePackedNormal(BounceWorldDirection(normal)), 0.f, material / 3.f);
}

// The mean of the texel's and its left, upper and upper left neighbours' normals, not normalized [NV: NRD :92-108 Navg, "needs to be
// unnormalized", :195 "yes, Navg"]. `NORMAL_AT(texel)`: the pass's own.
#define BOUNCE_MEAN_NORMAL(NORMAL_AT, texel)                                                                   \
  (0.25f * (NORMAL_AT(texel) + NORMAL_AT(max((texel) - int2(1, 0), 0)) + NORMAL_AT(max((texel) - int2(0, 1), 0)) \
            + NORMAL_AT(max((texel) - int2(1, 1), 0))))

// `pixel`, `depth`: the full-size pixel the texel's geometry is of and its depth buffer value; `position`, `normal`, `mean_normal`: in
// view space. Plants and cloth (BOUNCE_STRAND), whose texels are of another blade or thread each frame, take NRD's test for strands (:228-239;
// its sample's 0.1, NRDSample.cpp:3477). A texel of another material never counts [NV: :279-283; the sample asks it of all materials for
// diffuse light, NRDSample.cpp:532, :550]: the grass a soldier leaves, whose limit is the wide one, takes none of his light.
BounceTaps BounceTapsAt(int2 pixel, float depth, float3 position, float3 normal, float3 mean_normal) {
  const float3 previous = BouncePrevious(position);
  float2 place = previous.xy;
  float2 motion;
  // The motion holds no change of the distance (OP-257): `previous.z` stays the camera's, as NRD fills it in for a motion in two
  // dimensions (:149-150).
  if (BounceOwnMotion(pixel, depth, motion)) place = float2(pixel) + 0.5f + motion + float2(LB.jitter_change_x, LB.jitter_change_y);

  const float distance = length(position);
  const float2 viewport = BounceViewportSize();
  // How far the point moved on the screen, in texels, less the camera's turn (`turned`: a point so far along the same ray that no step moves
  // it): the longer of the camera's step alone and of that with the thing's own way [NV: :217-220, both ComputeParallaxInPixels; before a
  // still camera the first is 0 on whatever walks].
  const float2 turned = BouncePrevious(position * 1e4f).xy;
  const float parallax = max(length(turned - previous.xy), length(turned - place)) / LB.scale;
  const float facing = lerp(abs(dot(normal, position)) / distance, 1.f, saturate(parallax / 30.f));
  const float slack = (1.f + LB.jitter_delta) * LB.scale / viewport.y;
  float share = 0.01f + slack;
  const uint material = BounceMaterial(pixel);
  if (material == BOUNCE_STRAND) {
    const float moved = saturate(parallax);
    share = lerp(0.25f, 0.1f + slack, moved * moved * (3.f - 2.f * moved));
  }
  // The view's height (its shorter side) at the point's distance x the share, more where the surface is seen at a flat angle.
  const float tolerance = min(viewport.x, viewport.y) / BouncePixelsPerMetre(distance) * saturate(share / max(0.05f, facing));
  // Within 89 degrees; while the camera hardly moves, a quarter less of the cosine (its pattern of jitter meets other bumps).
  const float least_cosine = 0.017452406f - 0.25f * saturate(1.f - parallax / 0.25f);
  const float3 world_normal = BounceWorldDirection(mean_normal);

  // The last frame's view may have had another size, whose texels stay in the texture beyond a smaller one's [NV: :190, :253 gRectSizePrev].
  const float2 last_viewport = BounceLastViewportSize();
  const float2 last_texels = ceil(last_viewport / LB.scale);
  [flatten]
  if (any(last_viewport != viewport)) place *= last_viewport / viewport;
  const float2 coordinate = (place - 0.5f) / LB.scale;
  const int2 base = int2(floor(coordinate));
  const float2 blend = coordinate - base;
  BounceTaps taps;
  taps.base = base;
  taps.weights = 0.f;
  taps.placed = 0.f;
#if defined(LIGHT_BOUNCE_SHORT_HISTORY)
  uint held = 0u;
#endif
  [unroll]
  for (uint index = 0u; index < 4u; ++index) {
    const int2 tap = int2(index & 1u, index >> 1);
    const int3 texel = int3(base + tap, 0);
    const float last_distance = t_history.Load(texel).a;
    const float4 last_surface = t_history_surface.Load(texel);
    const float2 weights = (tap == 1) ? blend : (1.f - blend);
    const bool there = last_distance > 0.f && all(float2(texel.xy) < last_texels) && abs(last_distance - previous.z) <= tolerance;
    const bool same = there && dot(BounceUnpackedNormal(last_surface.xy), world_normal) > least_cosine
                      && uint(last_surface.w * 3.f + 0.5f) == material;
    taps.weights[index] = same ? (weights.x * weights.y) : 0.f;
    taps.placed[index] = there ? (weights.x * weights.y) : 0.f;
#if defined(LIGHT_BOUNCE_SHORT_HISTORY)
    held += same ? 1u : 0u;
#endif
  }
  taps.sum = dot(taps.weights, 1.f);
#if defined(LIGHT_BOUNCE_SHORT_HISTORY)
  taps.place = place;
  taps.blend = blend;
  taps.last_texel = int2(last_texels) - 1;
  // The eight by the distance and the material, at the view's edge its last texels again (hers stops at the texture's edge
  // and reads what lies beyond a smaller view) [NV: NRD RELAX_TemporalAccumulation.cs.hlsl:88-139].
  bool around = true;
  [unroll]
  for (uint ring = 0u; ring < 8u; ++ring) {
    const int2 across = int2(ring & 1u, ((ring & 2u) != 0u) ? 2 : -1);
    const int3 texel = int3(clamp(base + ((ring < 4u) ? across : across.yx), 0, taps.last_texel), 0);
    const float ring_distance = t_history.Load(texel).a;
    around = around && ring_distance > 0.f && abs(ring_distance - previous.z) < tolerance
             && uint(t_history_surface.Load(texel).w * 3.f + 0.5f) == material;
  }
  taps.whole = held == 4u && around;
#endif
  return taps;
}

// The last frame's picture read as light: where none of the four held the same surface, those of its distance alone. The strict question
// first, then one without it [NV: RTXDI GI/TemporalResampling.hlsli:69-119 enableFallbackSampling, on by default]; whoever reads the last
// frame as light asks no material [NV: NRD-Sample RaytracingShared.hlsli:1384 ReprojectIrradiance; three.js ReprojectedBeautyNode.js].
// Between blades of grass the material alone, under the jitter of a still camera, refuses all four for 3 to 19 % of the blades, others in
// each frame. Never for a history that is kept (the resolve, the trace).
BounceTaps BounceLightTaps(BounceTaps taps) {
  if (taps.sum <= 0.010001455f) {
    taps.weights = taps.placed;
    taps.sum = dot(taps.placed, 1.f);
  }
  return taps;
}
#elif defined(LIGHT_BOUNCE_SHORT_HISTORY)
// By the camera's motion and the distance alone (the games without BOUNCE_OWN_MOTION): BounceHistory's own test, below.
BounceTaps BounceTapsAt(float3 view_position) {
  const float3 previous = BouncePrevious(view_position);
  const float2 coordinate = (previous.xy - 0.5f) / LB.scale;
  const float2 blend = coordinate - floor(coordinate);
  const float tolerance = (0.02999902f + 0.02f * LB.scale) * previous.z;
  BounceTaps taps;
  taps.base = int2(floor(coordinate));
  taps.weights = 0.f;
  taps.place = previous.xy;
  taps.blend = blend;
  taps.last_texel = int2(ceil(BounceViewportSize() / LB.scale)) - 1;
  taps.whole = true;
  [unroll]
  for (uint index = 0u; index < 16u; ++index) {
    const int2 tap = int2(index & 3u, index >> 2) - 1;
    const bool inner = all(tap == clamp(tap, 0, 1));
    if (!inner && all(tap != clamp(tap, 0, 1))) continue;  // a corner
    const int2 texel = taps.base + tap;
    const bool same = abs(t_history.Load(int3(inner ? texel : clamp(texel, 0, taps.last_texel), 0)).a - previous.z) < tolerance;
    taps.whole = taps.whole && same;
    const float2 weights = (tap == 1) ? blend : (1.f - blend);
    if (inner) taps.weights[tap.x + 2 * tap.y] = same ? (weights.x * weights.y) : 0.f;
  }
  taps.sum = dot(taps.weights, 1.f);
  return taps;
}
#endif

#if defined(BOUNCE_OWN_MOTION) || defined(LIGHT_BOUNCE_SHORT_HISTORY)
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
