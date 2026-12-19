/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_SSS_SOFT_HLSLI_
#define SRC_GAMES_TWATTILA_SSS_SOFT_HLSLI_

// Screen-space shadows' Softer Away from the Caster, the two steps on the sun's disk around a pixel (sss_soft.cs_5_0.hlsl:
// Attila's). The includer defines first, each at an int2 pixel: SSS_SOFT_DISTANCE(pixel) the surface's distance (X30's
// 1 / (A - depth), A the depth at infinity), SSS_SOFT_PENUMBRA(pixel) its penumbra radius in render pixels and
// SSS_SOFT_OCCLUSION(pixel) the occlusion. Only the same surface counts (distance within 2%). The pattern stays the same
// every frame.
// [REF, adapted: Fernando 2005, Percentage-Closer Soft Shadows, section 3: a search, the penumbra's width, then a filter
// with a kernel in proportion to it; section 4: 36 samples for the search and 64 for the filter there, to be changed with
// the light's size and the wanted quality.] [OURS: here on the screen, after the march, which already gave each shadowed
// pixel its penumbra from its own caster:
// - the search takes the widest penumbra that reaches the pixel, not the blockers' average: a lit pixel beside a shadow has
//   no caster of its own to average;
// - its second ring at half the radius: a ring finds only penumbras wider than its own distance;
// - 16 and 24 taps: pcss.hlsli's counts, not compared with the paper's 36 and 64; the pattern stands still, so fewer taps
//   show as steps, not as noise;
// - the tent, half the weight at the rim: all 24 taps spread as the radius grows along a shadow and the rim's move most, so
//   what they step onto changes the average less;
// - 2%: sss_blur.cs_5_0.hlsl's, so Softness and this stop at the same edges.]
static const int SSS_SOFT_SEARCH_TAPS = 16;  // two rings of 8: at the most radius and half of it
static const int SSS_SOFT_DISC_TAPS = 24;
static const float SSS_SOFT_GOLDEN_ANGLE = 2.39996323f;

// The largest radius whose penumbra reaches `pixel` (at `center_distance`; it may lie in the penumbra of a shadow next to
// it): its own or that of a tap around it, within `most` render pixels.
float SssSoftRadius(int2 pixel, int2 size, float center_distance, float most)
{
  const float same_surface = 0.02f * center_distance;
  float radius = SSS_SOFT_PENUMBRA(pixel);
  [unroll]
  for (int search = 0; search < SSS_SOFT_SEARCH_TAPS; ++search)
  {
    const float angle = (float)search * (6.28318530f / 8.f) + ((search >= 8) ? 0.39269908f : 0.f);
    const float reach = most * ((search >= 8) ? 0.5f : 1.f);
    const int2 tap = clamp(pixel + int2(round(float2(cos(angle), sin(angle)) * reach)), 0, size - 1);
    const float tap_radius = SSS_SOFT_PENUMBRA(tap);
    if (tap_radius > reach && abs(SSS_SOFT_DISTANCE(tap) - center_distance) <= same_surface) radius = max(radius, tap_radius);
  }
  return radius;
}

// The occlusion averaged over a fixed spiral disc of `radius` render pixels, a tent over it; below 1 the pixel's own.
float SssSoftOcclusion(int2 pixel, int2 size, float center_distance, float radius)
{
  const float same_surface = 0.02f * center_distance;
  float sum = SSS_SOFT_OCCLUSION(pixel);
  float total = 1.f;
  [branch] if (radius >= 1.f)
  {
    [unroll]
    for (int disc = 0; disc < SSS_SOFT_DISC_TAPS; ++disc)
    {
      const float share = sqrt(((float)disc + 0.5f) / (float)SSS_SOFT_DISC_TAPS);
      const float angle = (float)disc * SSS_SOFT_GOLDEN_ANGLE;
      const int2 tap = clamp(pixel + int2(round(float2(cos(angle), sin(angle)) * (share * radius))), 0, size - 1);
      const float weight = (abs(SSS_SOFT_DISTANCE(tap) - center_distance) <= same_surface) ? (1.f - 0.5f * share) : 0.f;
      sum += SSS_SOFT_OCCLUSION(tap) * weight;
      total += weight;
    }
  }
  return sum / total;
}

#endif  // SRC_GAMES_TWATTILA_SSS_SOFT_HLSLI_
