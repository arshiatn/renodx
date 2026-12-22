/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_AO_DENOISE_HLSLI_
#define SRC_GAMES_TWATTILA_AO_DENOISE_HLSLI_

// The ambient occlusion's denoiser as NVIDIA's RTXPT sample has it: GTAO's 4 x 4 filter (Jimenez et al. 2016 p. 5-6;
// [NV: RTXPT IntroSample AOSpatialPass.hlsl:49-81]), then the history and the upsample in one step [NV: RTXPT
// AOTemporalUpscale.hlsl:51-185]; written here from the paper and the sample's description, no line of theirs. Made for
// TileNoise (noise.hlsli). `scale`: the full size over the AO's (1 or more). Sizes are the view's part, which starts at
// texel 0, never the texture's: below 100% the rest holds old texels. "The same surface" compares distances along the ray;
// RTXPT the raw depth in the filter and the view's depth in the history: the same test to within 0.3% of the distance.
// Tests: test/tw_ao_denoise B1-B3.
//
// The includer defines, each a float2 (the AO, its distance from the camera; 0: nothing there) of an AO texel:
//   AO_LOAD(texel)          the pass's input: the raw AO for the filter, the filtered AO for AoAccumulate
//   AO_HISTORY_LOAD(texel)  the last frame's history
// The constants below are the shipped form's; a test build may set them (test/tw_ao_denoise's must-fail controls).

#ifndef AO_FILTER_DEPTH
#define AO_FILTER_DEPTH 0.05f  // [NV: AOSpatialPass.hlsl:54, AOTemporalUpscale.hlsl:59]
#endif
#ifndef AO_HISTORY_DEPTH
#define AO_HISTORY_DEPTH 0.10f  // [NV: AOTemporalUpscale.hlsl:140]
#endif
#ifndef AO_HISTORY_SHARE
#define AO_HISTORY_SHARE 0.9f  // [NV: RTXPT AORenderer.cpp:45]
#endif
// The history counts where the weights of its texels on the surface come to more than this.
#ifndef AO_HISTORY_WEIGHT
#define AO_HISTORY_WEIGHT 0.f  // [NV: AOTemporalUpscale.hlsl:154]
#endif
// The history clamp's window: mean +- k sigma of this frame's 3 x 3 (Salvi 2016). k is REBLUR's fast-history clamp number
// (its slow history clamped to its fast one; "1.1 is a safe value for occlusion denoising"); it meets NR11 W1b as the 1.5
// before it did, SAME against it in pass B (ruling_ao2.md Z5).
#ifndef AO_CLAMP_SIGMAS
#define AO_CLAMP_SIGMAS 1.1f  // [NV: NRD NRDSettings.h:298-301 fastHistoryClampingSigmaScale]
#endif
// [OURS-2: the floor. One sigma of the filtered AO is 0 on a flat surface and would stop the history: 1.1 sigma alone keeps
// 1.00 of a turn's 0.05 swing, with the floor 0.094 (tw_ao_denoise B3, arms N-C11n and N-C; bar 0.11).]
#ifndef AO_CLAMP_FLOOR
#define AO_CLAMP_FLOOR 0.05f
#endif

// The full-size pixel that AO texel `texel` stands for, of the `view_pixels` in view: one of the texel's two middle pixels
// each way by the other axis's parity, so that 2 x 2 texels cover four different places, in whole numbers [NV: RTXPT
// IntroSampleCommon.hlsli:124-134 HalfToFullRes]. [OURS: RTXPT's 2 x texel + offset is for half size only; this is its
// pixel at 1 and 2 and centred on the texel on average at 4/3, 4 and the render scales: floor((t + 1/4) s) where the other
// axis is even, ceil((t + 3/4) s) - 1 where it is odd, with s in whole AO_SCALE_UNITS, so that no compiler's rounding
// moves a pixel without `precise` (which kept the whole march from fusing).]
static const uint AO_SCALE_UNITS = 49152u;  // 3 x 2^14: 4/3 and 8/3 whole; below 2^32 up to 21845 pixels a side

int2 AoPixelOf(int2 texel, float scale, int2 view_pixels) {
  const uint units = uint(round(scale * AO_SCALE_UNITS));
  const uint2 odd = uint2(texel.yx) & 1u;
  const uint2 pixel = ((uint2(texel) * 4u + 1u + 2u * odd) * units + odd * (4u * AO_SCALE_UNITS - 1u))
                      / (4u * AO_SCALE_UNITS) - odd;
  return min(int2(pixel), view_pixels - 1);
}

// The full-size point `point` (a pixel's centre: + 0.5) among the AO's texels (a texel's centre: its index).
float2 AoPlaceOf(float2 full_point, float scale) {
  return full_point / scale - 0.5f;
}

bool AoSameSurface(float distance, float expected, float tolerance) {
  return distance > 0.f && abs(distance - expected) < tolerance * expected;
}

// The filter: the 4 x 4 texels around `texel` (-1 to +2) on its surface, each the same weight, so the tile's 16 directions
// sum whole. `view_texels`: the AO texels in view. The result and the texel's distance; nothing there: as it came. No texel
// on its surface (a view that does not start at texel 0): its own [NV: AOSpatialPass.hlsl:81].
float2 AoSpatialFilter(int2 texel, int2 view_texels) {
  const float2 center = AO_LOAD(texel);
  if (!(center.y > 0.f)) return center;
  float2 sum = 0.f;
  [unroll]
  for (int y = -1; y <= 2; ++y) {
    [unroll]
    for (int x = -1; x <= 2; ++x) {
      const float2 tap = AO_LOAD(clamp(texel + int2(x, y), 0, view_texels - 1));
      if (AoSameSurface(tap.y, center.y, AO_FILTER_DEPTH)) sum += float2(tap.x, 1.f);
    }
  }
  return float2((sum.y > 0.f) ? (sum.x / sum.y) : center.x, center.y);
}

// The 2 x 2 texels around `place`, bilinear, each only on the surface `expected` away: the sum and the weights' sum (0:
// none). `history`: of the history, else of the pass's input.
float2 AoTaps(float2 place, float expected, float tolerance, int2 texels, uniform bool history) {
  const int2 base = int2(floor(place));
  const float2 blend = place - base;
  float2 sum = 0.f;
  [unroll]
  for (int y = 0; y <= 1; ++y) {
    [unroll]
    for (int x = 0; x <= 1; ++x) {
      const int2 texel = clamp(base + int2(x, y), 0, texels - 1);
      const float2 tap = history ? AO_HISTORY_LOAD(texel) : AO_LOAD(texel);
      const float2 weights = (int2(x, y) == 1) ? blend : (1.f - blend);
      if (AoSameSurface(tap.y, expected, tolerance)) sum += float2(tap.x, 1.f) * (weights.x * weights.y);
    }
  }
  return sum;
}

// `held` (the history at a pixel) within this frame's filtered AO around the pixel: the 3 x 3 texels around its own
// (`place`) on its surface, mean +- AO_CLAMP_SIGMAS sigma, at least AO_CLAMP_FLOOR (variance clipping, Salvi 2016). Fewer
// than 5 of them (thin things, edges) say nothing: not held. [OURS-2: for pixels without a known motion alone; NVIDIA's
// history needs no clamp because its motion vectors cover everything that moves. 5: the most of the 9 texels, as the old
// resolve had it; the spread of fewer is one edge's, and one texel alone has none and would hold the history to this frame's
// noise.]
float AoHistoryClamp(float held, float2 place, float distance, int2 view_texels) {
  const int2 own = int2(floor(place + 0.5f));
  float3 moments = 0.f;  // count, sum, sum of squares
  [unroll]
  for (int y = -1; y <= 1; ++y) {
    [unroll]
    for (int x = -1; x <= 1; ++x) {
      const float2 tap = AO_LOAD(clamp(own + int2(x, y), 0, view_texels - 1));
      if (AoSameSurface(tap.y, distance, AO_FILTER_DEPTH)) moments += float3(1.f, tap.x, tap.x * tap.x);
    }
  }
  if (moments.x < 5.f) return held;
  const float mean = moments.y / moments.x;
  const float width = max(AO_CLAMP_SIGMAS * sqrt(max(moments.z / moments.x - mean * mean, 0.f)), AO_CLAMP_FLOOR);
  return clamp(held, mean - width, mean + width);
}

// The last frame of a full-size point, for AoAccumulate.
struct AoHistoryPoint {
  bool valid;             // the history counts (the same size, the frame before, no cut)
  float2 previous_point;  // where the point was, in full-size pixels (a centre: + 0.5)
  float expected;         // its distance from the camera then
  bool clamped;           // AoHistoryClamp: nothing says how it moved
};

// The AO at the full-size point `full_point` (a pixel's centre), `distance` from the camera: the filtered AO (AO_LOAD)
// upsampled along the surface, 10% of it with 90% of the last frames' at the place the point had then. No history there
// (off the screen, another surface): this frame's alone.
float AoAccumulate(float2 full_point, float distance, float scale, int2 view_pixels, int2 view_texels, AoHistoryPoint history) {
  const float2 place = AoPlaceOf(full_point, scale);
  const float2 now = AoTaps(place, distance, AO_FILTER_DEPTH, view_texels, false);
  float value = AO_LOAD(clamp(int2(floor(place)), 0, view_texels - 1)).x;
  if (now.y > 0.f) value = now.x / now.y;
  [branch]
  if (history.valid && all(history.previous_point >= 0.f) && all(history.previous_point < view_pixels)) {
    const float2 old = AoTaps(AoPlaceOf(history.previous_point, scale), history.expected, AO_HISTORY_DEPTH, view_texels, true);
    if (old.y > AO_HISTORY_WEIGHT) {
      float held = old.x / old.y;
      if (history.clamped) held = AoHistoryClamp(held, place, distance, view_texels);
      value = lerp(value, held, AO_HISTORY_SHARE);
    }
  }
  return saturate(value);
}

#endif  // SRC_GAMES_TWATTILA_AO_DENOISE_HLSLI_
