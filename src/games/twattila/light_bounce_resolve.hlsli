/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental), the resolve (light_bounce.hpp): this frame's trace (t40) and the last frames' bounce at
// this point (light_bounce_history.hlsli, t41: moved with the camera, kept where it was the same surface), the history
// held within this frame's neighbourhood: the 3 x 3 traced texels of the same surface give a mean and a spread per
// channel, and the history is clamped to mean +- 1.5 x spread, at least 10% of the mean [REF: variance clipping, Salvi
// 2016], so a soldier walking by leaves no trail although only the camera's motion is known. [OURS: Salvi gives mean +- k
// spreads, no k: 1.5, since a few rays' noise in 9 texels underestimates their spread; the 10% floor, since a flat light
// has none and would hold the history to this frame's noise; under 5 texels of the same surface no clamp, their spread
// says nothing; the same surface by distance within 5%, as the history's own test is.] The history's frames
// counted (t48 last frame's, SV_Target1 this one's): a newly seen spot averages its first frames evenly (1 / N, N at most
// 32), then at most LB.history of the history, 0.95 [REF: SVGF, Schied et al. 2017, as Falcor's sample has it:
// SVGFReproject.ps.slang:216, :221, SVGFPass.h:76 alpha 0.05]. Into the history (and, without the denoiser, what the
// apply reads). Directional Light Bounce (LB.directional, bitmask_sh.hlsli): the trace's (g, w) and zonal amplitude
// (t56-t57) and the history's (t58-t59) blended with the bounce's weights into SV_Target2-3, the history's scaled as its
// light was clipped and its g held within the 3 x 3's own (rvs_ S5), then w pinned at the texel's normal last, after
// every blend, clip and scale, so the texel stays exact at its normal whatever the history brought (shg_ S0 12.2).
// Game-neutral: the includer's light_bounce.hlsli first.
#include "./bitmask_sh.hlsli"
#include "./light_bounce.h"
#include "./light_bounce_geometry.hlsli"
#include "./light_bounce_history.hlsli"
#include "./stored_float.hlsli"

Texture2D<float4> t_traced : register(t40);  // the trace's output (alpha: its distance; negative: its history already)
Texture2D<float> t_history_frames : register(t48);  // the last history's frame count per texel
Texture2D<float4> t_traced_sh : register(t56);      // the trace's (g, w)
Texture2D<float> t_traced_zonal : register(t57);    // the trace's zonal amplitude
#if defined(BOUNCE_OWN_MOTION)
#define RESOLVE_NORMAL(texel) LoadGeometry(texel, 0u, 0u).normal
#endif

#if defined(LIGHT_BOUNCE_OPEN)
// The open share (light_bounce_trace.hlsli) beside the bounce, with its history, its weights and its count: one filter for all four
// channels, as SSRT3's (SSRT_HDRP.cs:218-255), so open + covered stays 1; on average alone where a window holds a history (its own: below).
Texture2D<float> t_history_open : register(t65);
Texture2D<float> t_traced_open : register(t66);
#endif

void main(float4 v0 : SV_Position0, out float4 o0 : SV_Target0, out float o1 : SV_Target1
#if defined(LIGHT_BOUNCE_OPEN)
          , out float o5 : SV_Target5
#endif
#if defined(BOUNCE_OWN_MOTION)
          , out float4 o4 : SV_Target4  // the next frame's t_history_surface
#endif
#if defined(LIGHT_BOUNCE_DIRECTIONAL)
          , out float4 o2 : SV_Target2, out float o3 : SV_Target3) {
#else
          ) {
  float4 o2;
  float o3;
#endif
  const int2 texel = int2(v0.xy);
  const float4 traced = t_traced.Load(int3(texel, 0));
  o0 = traced;
#if defined(LIGHT_BOUNCE_OPEN)
  o1 = LB.light_known;  // 0, no light came: the frame's second march behind the sun draw writes over it (light_bounce.hpp)
  o5 = t_traced_open.Load(int3(texel, 0));
#else
  o1 = 1.f;
#endif
#if defined(BOUNCE_OWN_MOTION)
  o4 = 0.f;
#endif
  o2 = 0.f;
  o3 = 0.f;
  const bool directional = BOUNCE_DIRECTIONAL;
  [branch]
  if (directional) {
    o2 = t_traced_sh.Load(int3(texel, 0));
    o3 = t_traced_zonal.Load(int3(texel, 0));
  }
#if defined(BOUNCE_OWN_MOTION)
  // Kept also where this frame keeps no history: the next one's may start here.
  const BounceGeometry geometry = LoadGeometry(texel, 0u, 0u);
  o4 = BouncePackedSurface(geometry.normal, BounceMaterial(texel * (int)LB.scale));
#endif
  if (!(abs(traced.a) > 0.f) || !(LB.history > 0.f)) return;
#if defined(BOUNCE_OWN_MOTION)
  // Where this texel was, and the count there, of the same texels as the light [NV: NRD REBLUR_TemporalAccumulation.cs.hlsl:309].
  const BounceTaps taps = BounceTapsAt(texel * (int)LB.scale, asfloat(t_prepared_geometry.Load(int3(texel, 0)).x), geometry.position,
                                       geometry.normal, BOUNCE_MEAN_NORMAL(RESOLVE_NORMAL, texel));
  float frames = 0.f;
  [unroll]
  for (uint index = 0u; index < 4u; ++index) {
    frames += t_history_frames.Load(int3(taps.base + int2(index & 1u, index >> 1), 0)) * taps.weights[index];
  }
  frames = (taps.sum > 0.f) ? (frames / taps.sum) : 0.f;
#else
  // Where this texel was: the count there (the nearest texel's).
  const BounceGeometry geometry = LoadGeometry(texel, 0u, 0u);
  const float3 position = geometry.position;
  const float3 previous = BouncePrevious(position);
  const float frames = t_history_frames.Load(int3(int2(floor(previous.xy / LB.scale)), 0));
#endif
  // Checkerboard: the trace kept the history (no new frame).
  if (traced.a < 0.f) {
    o0 = float4(traced.rgb, -traced.a);
    o1 = frames;
    [branch]
    if (directional) {
      const BitmaskShLight pinned = BitmaskShPinned(o2.xyz, o3, geometry.normal);
      o2 = NearestHalf(float4(pinned.g, pinned.w));
      o3 = pinned.zonal;
    }
    return;
  }
  float3 sum = 0.f;
  float3 squares = 0.f;
  float count = 0.f;
  float3 g_sum = 0.f;
  float3 g_squares = 0.f;
  [unroll]
  for (int y = -1; y <= 1; ++y) {
    [unroll]
    for (int x = -1; x <= 1; ++x) {
      const float4 neighbour = t_traced.Load(int3(texel + int2(x, y), 0));
      if (abs(abs(neighbour.a) - traced.a) < 0.049988326f * traced.a) {
        sum += neighbour.rgb;
        squares += neighbour.rgb * neighbour.rgb;
        count += 1.f;
        [branch]
        if (directional) {
          const float3 g = t_traced_sh.Load(int3(texel + int2(x, y), 0)).xyz;
          g_sum += g;
          g_squares += g * g;
        }
      }
    }
  }
  const float3 mean = sum / count;
  const float3 spread = sqrt(max(squares / count - mean * mean, 0.f));
  float4 history_sh;
  float history_zonal;
#if defined(BOUNCE_OWN_MOTION)
  const float4 history = BounceHistory(taps, directional, history_sh, history_zonal);
#else
  const float4 history = BounceHistory(position, directional, history_sh, history_zonal);
#endif
  [flatten]
  if (history.a > 0.009999861f) {
    // Fewer than 5 of the same surface (thin things, edges): their spread says nothing (one alone has none, which would
    // hold the history to this frame's noise).
    const float3 width = (count >= 5.f) ? max(1.5f * spread, 0.1f * mean) : 1e30f;
    const float3 held = clamp(history.rgb, mean - width, mean + width);
    // [OURS: partly the same surface, fewer frames trusted: SVGF's test is per tap too, but it keeps the whole count.]
    const float trusted = frames * saturate(2.f * history.a);
    const float kept = min(trusted / (trusted + 1.f), LB.history);
    o0.rgb = NearestHalf(float4(lerp(traced.rgb, held, kept), 0.f)).rgb;
    o1 = min(trusted + 1.f, 32.f);
#if defined(LIGHT_BOUNCE_OPEN)
    // The window of GT-VBAO's own pass (ao_denoise.hlsli AoHistoryClamp, OP-078, OP-079): the 3 x 3's mean +- 1.1 spreads, at least 0.05, of
    // this frame's share filtered 4 x 4 [NV: the filter is RTXPT 1.9.0's AOSpatialPass.hlsl:49-81, 1.1 NRD's, NRDSettings.h:298-301 "a safe value
    // for occlusion denoising"; RTXPT's history has no window]. Of one slice a texel it was wider than what a man shades: his shade stayed on
    // the ground for half a second after him. What goes into the history is the slice itself, as the bounce's: filtered, the two would not add up.
    float2 across[6][3];  // four texels side by side: the sum on this surface, how many
    [unroll]
    for (int row = 0; row < 6; ++row) {
      float2 beside[6];
      [unroll]
      for (int column = 0; column < 6; ++column) {
        const int3 near = int3(texel + int2(column, row) - 2, 0);
        const bool same = abs(abs(t_traced.Load(near).a) - traced.a) < 0.049988326f * traced.a;
        beside[column] = same ? float2(t_traced_open.Load(near), 1.f) : 0.f;
      }
      [unroll]
      for (int start = 0; start < 3; ++start) across[row][start] = beside[start] + beside[start + 1] + beside[start + 2] + beside[start + 3];
    }
    float2 open_sums = 0.f;  // of the nine on this surface: `count`
    [unroll]
    for (int place = 0; place < 9; ++place) {
      const int3 near = int3(texel + int2(place % 3, place / 3) - 1, 0);
      const float2 filtered = across[place / 3][place % 3] + across[place / 3 + 1][place % 3] + across[place / 3 + 2][place % 3] + across[place / 3 + 3][place % 3];
      const float open = filtered.x / max(filtered.y, 1.f);
      if (abs(abs(t_traced.Load(near).a) - traced.a) < 0.049988326f * traced.a) open_sums += float2(open, open * open);
    }
    float history_open = 0.f;
    [unroll]
    for (uint last = 0u; last < 4u; ++last) {
      history_open += t_history_open.Load(int3(taps.base + int2(last & 1u, last >> 1), 0)) * taps.weights[last] / taps.sum;
    }
    const float open_mean = open_sums.x / count;
    const float open_width = (count >= 5.f) ? max(1.1f * sqrt(max(open_sums.y / count - open_mean * open_mean, 0.f)), 0.05f) : 1.f;
    o5 = lerp(o5, clamp(history_open, open_mean - open_width, open_mean + open_width), kept);
#endif
    // Directional: the history's direction and zonal amplitude as its light was clipped (at most 4 x), its g then held
    // within the 3 x 3's: per component mean +- 1.5 x spread, at least 10% of the mean light's luminance. [OURS: no paper
    // clips a spherical harmonic's amplitude; scaled and held alike, the direction stays in step with the light.]
    [branch]
    if (directional) {
      const float history_y = dot(history.rgb, BITMASK_SH_LUMINANCE);
      const float clip_scale = (history_y > 0.f) ? min(dot(held, BITMASK_SH_LUMINANCE) / history_y, 4.f) : 1.f;
      const float3 g_mean = g_sum / count;
      const float3 g_spread = sqrt(max(g_squares / count - g_mean * g_mean, 0.f));
      const float3 g_width = (count >= 5.f) ? max(1.5f * g_spread, 0.1f * dot(mean, BITMASK_SH_LUMINANCE)) : 1e30f;
      const float3 g_held = clamp(history_sh.xyz * clip_scale, g_mean - g_width, g_mean + g_width);
      o2.xyz = lerp(o2.xyz, g_held, kept);
      o3 = lerp(o3, history_zonal * clip_scale, kept);
    }
  }
  [branch]
  if (directional) {
    const BitmaskShLight pinned = BitmaskShPinned(o2.xyz, o3, geometry.normal);
    o2 = NearestHalf(float4(pinned.g, pinned.w));
    o3 = pinned.zonal;
  }
}
