/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_LIGHT_BOUNCE_SHORT_HISTORY_HLSLI_
#define SRC_GAMES_TWATTILA_LIGHT_BOUNCE_SHORT_HISTORY_HLSLI_

// Light Bounce (Experimental): what the two passes of its history share (light_bounce.hpp SHORT_HISTORY_BUILT): light_bounce_fast, then
// light_bounce_resolve. The temporal part of NVIDIA's RELAX [NV: NRD 8f54396 RELAX_TemporalAccumulation.cs.hlsl,
// RELAX_HistoryClamping.cs.hlsl]: a short history beside the long one, both averaged evenly while they are young, the long one held within
// the short one's neighbourhood. One raw frame's neighbourhood in its place cut 4 to 23 % of the light off: of one ray a texel most texels
// bring nothing and a few very much. Left out of hers: the blur in front (RTXPT's is 0 too), the history fix, the anti-firefly, the confidence
// input. Game-neutral: the includer's light_bounce.hlsli first.
#if !defined(LIGHT_BOUNCE_SHORT_HISTORY)
#define LIGHT_BOUNCE_SHORT_HISTORY
#endif
#include "./light_bounce.h"
#include "./light_bounce_geometry.hlsli"
#include "./light_bounce_history.hlsli"

Texture2D<float4> t_traced : register(t40);  // the trace's output (alpha: its distance; negative: its history already; 0: the sky)
// Alpha: how many frames both histories hold there, 0 the sky. light_bounce_fast's: the last frame's, as the resolve kept it; the resolve's:
// this frame's from light_bounce_fast, whose count is not rounded.
Texture2D<float4> t_fast : register(t48);
Texture2D<float4> t_traced_sh : register(t56);    // the trace's (g, w)
Texture2D<float> t_traced_zonal : register(t57);  // the trace's zonal amplitude

#define SHORT_HISTORY_NORMAL(texel) LoadGeometry(texel, 0u, 0u).normal

// The last frame's four texels of this surface, the same in both passes.
BounceTaps ShortHistoryTaps(int2 texel, BounceGeometry geometry) {
#if defined(BOUNCE_OWN_MOTION)
  return BounceTapsAt(texel * (int)LB.scale, asfloat(t_prepared_geometry.Load(int3(texel, 0)).x), geometry.position, geometry.normal,
                      BOUNCE_MEAN_NORMAL(SHORT_HISTORY_NORMAL, texel));
#else
  return BounceTapsAt(geometry.position);
#endif
}

// Fewer of the same surface are none.
static const float LEAST_FOUND = 0.01f;

// The light of one of the two histories there: by Catmull-Rom over the twelve texels where all of them held this surface, else over the four by
// their own weights; never below 0, where the curve's waves would take it [NV: RELAX_TemporalAccumulation.cs.hlsl:157-192, Common.hlsli:64,
// :614-658; her five bilinear reads are these twelve texels]. Directions, counts and the open share take the four [NV: :199-219].
float3 ShortHistoryLight(Texture2D<float4> history, BounceTaps taps) {
  float3 sum = 0.f;
  float whole = 0.f;
  [branch]
  if (taps.whole) {
    const float2 blend = taps.blend;
    const float2 shares[4] = {blend * (blend * (1.f - 0.5f * blend) - 0.5f), blend * blend * (1.5f * blend - 2.5f) + 1.f,
                              blend * (blend * (2.f - 1.5f * blend) + 0.5f), blend * blend * (0.5f * blend - 0.5f)};
    [unroll]
    for (uint index = 0u; index < 16u; ++index) {
      const uint2 at = uint2(index & 3u, index >> 2);
      if (all(at % 3u == 0u)) continue;  // a corner
      const float weight = shares[at.x].x * shares[at.y].y;
      sum += history.Load(int3(clamp(taps.base + int2(at) - 1, 0, taps.last_texel), 0)).rgb * weight;
      whole += weight;
    }
  } else {
    [unroll]
    for (uint tap = 0u; tap < 4u; ++tap) sum += history.Load(int3(taps.base + int2(tap & 1u, tap >> 1), 0)).rgb * taps.weights[tap];
    whole = taps.sum;
  }
  return (whole > LEAST_FOUND) ? max(sum / whole, 0.f) : 0.f;
}

#endif  // SRC_GAMES_TWATTILA_LIGHT_BOUNCE_SHORT_HISTORY_HLSLI_
