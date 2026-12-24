/*
 * Copyright (c) 2014-2021, NVIDIA CORPORATION. All rights reserved.
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The luminance NVIDIA's tone mapper shows as white in this scene: the mean of the histogram's share between 0.80 and 0.95
// [NV: Donut shaders/passes/exposure_cs.hlsl; ToneMappingPasses.h:41-42], x its white point / its exposure scale [NV:
// tonemapping_ps.hlsl ConvertToLDR: scale x luminance / mean = white point is 1; ToneMappingPasses.h:47-48]. No adaptation and
// no limits of its own: the game's follow (autoexposure00).
#include "./exposure_histogram.hlsli"

Buffer<uint> t_histogram : register(t0);
RWTexture2D<float> u_shown_white : register(u0);

#define SHARE_LOW 0.80f
#define SHARE_HIGH 0.95f
#define WHITE_POINT 3.f
#define EXPOSURE_BIAS (-0.5f)

[numthreads(1, 1, 1)]
void main()
{
  uint bin;
  float total = 0.f;
  [loop]
  for (bin = 0u; bin < HISTOGRAM_BINS; ++bin) total += float(t_histogram[bin]) / HISTOGRAM_ONE;

  float below = 0.f;
  float light = 0.f;
  float pixels = 0.f;
  [loop]
  for (bin = 0u; bin < HISTOGRAM_BINS; ++bin) {
    const float count = float(t_histogram[bin]) / HISTOGRAM_ONE;
    // A bin that touches the share counts whole.
    if (total * SHARE_LOW <= below + count && below <= total * SHARE_HIGH) {
      light += exp2(bin * (HISTOGRAM_STOPS / HISTOGRAM_BINS) + HISTOGRAM_MIN_LOG2) * count;
      pixels += count;
    }
    below += count;
  }
  u_shown_white[uint2(0, 0)] = (pixels > 0.f) ? (light / pixels * (WHITE_POINT / exp2(EXPOSURE_BIAS))) : 0.f;
}
