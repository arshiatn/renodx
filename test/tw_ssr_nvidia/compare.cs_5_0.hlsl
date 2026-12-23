/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// test/tw_ssr_nvidia: two results of one march, counted (tests.cpp Counts). The light is the hit pixel's number + 1 and 1,
// x the weight.
cbuffer compare : register(b0)
{
  uint2 g_view;
  uint2 g_texels;
  float g_scale;
}

Texture2D<float4> t_ours : register(t0);
Texture2D<float4> t_hers : register(t1);  // full size
Texture2D<float> t_depth : register(t2);
RWByteAddressBuffer b_counts : register(u0);

#include "../../src/games/twattila/reflection_pixel.hlsli"

int2 HitPixel(float4 value)
{
  return (value.b > 0.f) ? int2(round(value.rg / value.b)) - 1 : -1;
}

void Count(uint index, bool counts)
{
  if (counts) b_counts.InterlockedAdd(index * 4u, 1u);
}

[numthreads(8, 8, 1)]
void main(uint2 texel : SV_DispatchThreadID)
{
  if (any(texel >= g_texels)) return;
  const uint2 pixel = ReflectionPixel(texel, g_scale, g_view);
  const float4 ours = t_ours.Load(int3(texel, 0));
  const float4 hers = t_hers.Load(int3(pixel, 0));
  const bool shown = ours.a > 0.f || hers.a > 0.f;
  const bool other = shown && ((ours.a > 0.f) != (hers.a > 0.f) || any(HitPixel(ours) != HitPixel(hers)));
  Count(0u, true);
  Count(1u, shown);
  Count(2u, other);
  const bool confidence_off = shown && !other && abs(ours.a - hers.a) > 2e-3f;
  Count(3u, confidence_off);
  Count(4u, shown && !other && abs(ours.b - hers.b) > 1e-3f * max(hers.b, 1e-6f));
  Count(5u, t_depth.Load(int3(pixel, 0)) < 1.f);
  Count(6u, ours.a > 0.5f);
  // A hit less than 30 times as far away as the ray's start (1 / view depth = 1 - depth): farther ones hold little but rounding.
  Count(7u, confidence_off && 1.f - t_depth.Load(int3(pixel, 0)) < 30.f * (1.f - t_depth.Load(int3(HitPixel(ours), 0))));
}
