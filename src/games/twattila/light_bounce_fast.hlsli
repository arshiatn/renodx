/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental), the short history (light_bounce.hpp SHORT_HISTORY_BUILT), drawn between the trace and the resolve
// (light_bounce_resolve.hlsli) in a frame that keeps a history: the last frames' short average (t48, the resolve's) at the place this texel
// had then, with this frame's trace (t40) in it by 1 / (M + 1), or evenly while it is younger; alpha the number of frames both histories
// hold [NV: NRD 8f54396 RELAX_TemporalAccumulation.cs.hlsl:212-219, :563-594, :614-638]. N, the long history's frames, comes with
// LB.history = N / (N + 1); M is a fifth of it [NV: RTXPT NrdConfig.cpp:35, :39], at least 4 [NV: NRD README.md:931-934: more than the
// frames of the history fix, 3]. A texel the Checkerboard left out (t40's alpha below 0) keeps its history; its count does not go up, and goes
// down as the others' where only a part of it was found or the surface was seen flatter. Directional Light Bounce: the short history
// of (g, w) and of the zonal amplitude (t58-t59) with the same weights and the same share.
#include "./light_bounce_short_history.hlsli"
#include "./stored_float.hlsli"

void main(float4 v0 : SV_Position0, out float4 o0 : SV_Target0
#if defined(LIGHT_BOUNCE_DIRECTIONAL)
          , out float4 o1 : SV_Target1, out float o2 : SV_Target2
#endif
) {
  const int2 texel = int2(v0.xy);
  const float4 traced = t_traced.Load(int3(texel, 0));
  o0 = 0.f;
#if defined(LIGHT_BOUNCE_DIRECTIONAL)
  o1 = 0.f;
  o2 = 0.f;
#endif
  if (traced.a == 0.f) return;  // the sky
  const bool is_new = traced.a > 0.f;
  const float most_frames = 1.f / (1.f - LB.history);  // N + 1
  const float most_short_frames = max(floor((most_frames - 1.f) / 5.f + 0.01f), 4.f) + 1.f;  // M + 1

  const BounceGeometry geometry = LoadGeometry(texel, 0u, 0u);
  const BounceTaps taps = ShortHistoryTaps(texel, geometry);
  const bool placed = taps.sum > LEAST_FOUND;
  const float3 last = ShortHistoryLight(t_fast, taps);
  float last_frames = 0.f;
  float4 last_sh = 0.f;
  float last_zonal = 0.f;
  [unroll]
  for (uint index = 0u; index < 4u; ++index) {
    const int3 tap = int3(taps.base + int2(index & 1u, index >> 1), 0);
    const float weight = placed ? (taps.weights[index] / taps.sum) : 0.f;
    last_frames += t_fast.Load(tap).a * weight;
#if defined(LIGHT_BOUNCE_DIRECTIONAL)
    last_sh += t_history_sh.Load(tap) * weight;
    last_zonal += t_history_zonal.Load(tap) * weight;
#endif
  }
  // 0: nothing there, or a short history made only now, behind frames that kept none, whose light and distances stand (light_bounce.hpp
  // HasShortHistory). Then the trace's light whole, what the Checkerboard left out too: there it is the long history's [NV: :583-584, :613-620: a
  // history that starts again counts 1 and takes the frame's light whole, in the texels her checkerboard left out as well].
  const bool found = last_frames > 0.f;
  // Where only a part of the four held this surface the history counts as shorter, so that it does not stay for long, and where the surface was
  // seen flatter in the last frame, whose texels are stretched now [NV: :566-581].
  float quality = min(taps.sum, 1.f);
  const float facing = abs(dot(geometry.normal, normalize(geometry.position)));
  const float last_facing = abs(dot(BounceWorldDirection(geometry.normal), BounceLastDirection(taps.place)));
  const float stretched = (last_facing + 1e-3f) / (facing + 1e-3f);
  quality *= lerp(0.1f, 1.f, saturate(stretched * stretched * stretched * stretched));
  const float frames = found ? clamp((last_frames + (is_new ? 1.f : 0.f)) * sqrt(quality), 1.f, most_frames) : 1.f;
  const float share = found ? (is_new ? max(1.f / most_short_frames, 1.f / frames) : 0.f) : 1.f;
  o0 = NearestHalf(float4(lerp(last, traced.rgb, share), frames));
#if defined(LIGHT_BOUNCE_DIRECTIONAL)
  if (BOUNCE_DIRECTIONAL) {
    o1 = NearestHalf(lerp(last_sh, t_traced_sh.Load(int3(texel, 0)), share));
    o2 = NearestHalf(float4(lerp(last_zonal, t_traced_zonal.Load(int3(texel, 0)), share), 0.f, 0.f, 0.f)).x;
  }
#endif
}
