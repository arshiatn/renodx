/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Erf, ErfInverse and the facet's drawing in WaterFacetRay are written after NVIDIA's MDL SDK, src/mdl/jit/libbsdf/libbsdf_utilities.h
 * (a3df206: erff, erfinvf, hvd_beckmann_sample_vndf), BSD 3-Clause, docs/licenses/NVIDIA_MDL_SDK_LICENSE.txt:
 * Copyright 2026 NVIDIA Corporation. All rights reserved.
 */

// Far Water From Waves (R-2824): a ray off one facet of a river's waves in a pixel.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_WATER_FACET_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_WATER_FACET_HLSLI_

#include "../water_lobe.hlsli"

float Erf(float x) {
  const float size = abs(x);
  const float square = x * x;
  if (size > 0.921875f) {
    float r = (1.72948930e-5f * size - 3.83208680e-4f) * square + (3.88393435e-3f * size - 2.42545605e-2f);
    r = r * size + 1.06777847e-1f;
    r = r * size + 6.34846687e-1f;
    r = r * size + 1.28717512e-1f;
    r = 1.f - exp(-(r * size + size));
    return (x < 0.f) ? -r : r;
  }
  float r = -5.99104969e-4f;
  r = r * square + 4.99339588e-3f;
  r = r * square - 2.67667342e-2f;
  r = r * square + 1.12818025e-1f;
  r = r * square - 3.76124859e-1f;
  r = r * square + 1.28379151e-1f;
  return r * x + x;
}

// Never asked at 1 or beyond: the value there has no end.
float ErfInverse(float x) {
  x = clamp(x, -0.999999f, 0.999999f);
  float w = -log((1.f - x) * (1.f + x));
  float p;
  if (w < 5.f) {
    w -= 2.5f;
    p = 2.81022636e-08f;
    p = 3.43273939e-07f + p * w;
    p = -3.5233877e-06f + p * w;
    p = -4.39150654e-06f + p * w;
    p = 0.00021858087f + p * w;
    p = -0.00125372503f + p * w;
    p = -0.00417768164f + p * w;
    p = 0.246640727f + p * w;
    p = 1.50140941f + p * w;
  } else {
    w = sqrt(w) - 3.f;
    p = -0.000200214257f;
    p = 0.000100950558f + p * w;
    p = 0.00134934322f + p * w;
    p = -0.00367342844f + p * w;
    p = 0.00573950773f + p * w;
    p = -0.0076224613f + p * w;
    p = 0.00943887047f + p * w;
    p = 1.00167406f + p * w;
    p = 2.83297682f + p * w;
  }
  return p * x;
}

// The mirrored ray of a facet drawn from the waves' slopes as `view` (to the eye) sees them, each by the area it shows and none by less than
// LEAST_SEEN [NV: WaveWorks 2.2.0 OceanSurfacePS.hlsl:495-544 MicrofacetReflection, f542135, MIT: the slopes' whole covariance round their mean,
// in the frame of the level water; Heitz and d'Eon 2014, drawn by Jakob's "sample11" as the MDL SDK writes it]. The draws' plain mean of a
// picture is its sum over the facets. The mean may look away from the eye (`seen_mean` below 0: its sign stays, the MDL SDK's caller takes
// its size). A ray that would go down is turned up at the level water, the game's rule (2E9F5935 `mov r4.w, |r4.y|`).
// `density`: of the direction, before that turn.
float3 WaterFacetRay(WaterLobe lobe, float3 view, float2 random, out float density) {
  static const float ROOT_2 = 1.41421356f;
  static const float INVERSE_ROOT_PI = 0.56418958f;
  static const float LEAST_SEEN = 0.001f;
  const float2 mean = lobe.normal.xz / lobe.normal.y;
  const float3 spread = lobe.spread;
  // The view as the slopes' own deviations see it: its part along the mean facet, and across.
  float seen_mean = view.y + dot(view.xz, mean);
  seen_mean = (seen_mean < 0.f) ? min(seen_mean, -1e-6f) : max(seen_mean, 1e-6f);
  const float2 stretched = ROOT_2 * float2(spread.x * view.x + spread.y * view.z, spread.z * view.z);
  const float stretched_length = length(stretched);
  const float across = max(stretched_length, 1e-6f);
  const float2 turn = (stretched_length < 1e-6f) ? float2(1.f, 0.f) : (stretched / across);
  const float cot_theta = seen_mean / across;
  const float tan_theta = across / seen_mean;
  const float top = Erf(cot_theta);

  // What the seen facets show, and what the others are given.
  const float seen = 0.5f * max(seen_mean * (1.f + top) + INVERSE_ROOT_PI * across * exp(-cot_theta * cot_theta), 0.f);
  const float hidden = LEAST_SEEN * 0.5f * (1.f - top);
  const float hidden_share = hidden / (seen + hidden);
  random = clamp(random, 1e-6f, 1.f - 1e-6f);
  const bool from_behind = random.x < hidden_share;
  float2 slope;
  if (from_behind) {
    slope.x = ErfInverse(top + (random.x / hidden_share) * (1.f - top));
  } else {
    const float pick = (random.x - hidden_share) / (1.f - hidden_share);
    const float theta = atan2(across, seen_mean);
    float low = -1.f;
    float high = top;
    float b = top - (1.f + top) * pow(1.f - pick, 1.f + theta * (-0.876f + theta * (0.4265f - theta * 0.0594f)));
    const float normalization = 1.f / (1.f + top + INVERSE_ROOT_PI * tan_theta * exp(-cot_theta * cot_theta));
    slope.x = 0.f;
    [loop]
    for (uint look = 0u; look < 3u; ++look) {
      if (!(b >= low && b <= high)) b = 0.5f * (low + high);
      slope.x = ErfInverse(b);
      const float value = normalization * (1.f + b + INVERSE_ROOT_PI * tan_theta * exp(-slope.x * slope.x)) - pick;
      if (abs(value) < 1e-5f) break;
      if (value > 0.f) {
        high = b;
      } else {
        low = b;
      }
      b -= value / ((1.f - slope.x * tan_theta) * normalization);
    }
  }
  slope.y = ErfInverse(2.f * random.y - 1.f);

  const float2 turned = -float2(turn.x * slope.x - turn.y * slope.y, turn.y * slope.x + turn.x * slope.y);
  const float2 tilt = mean + ROOT_2 * float2(spread.x * turned.x, spread.y * turned.x + spread.z * turned.y);
  float3 facet = normalize(float3(tilt.x, 1.f, tilt.y));
  density = exp(-dot(turned, turned)) / max(6.2831853f * spread.x * spread.z, 1e-12f) / (4.f * pow(facet.y, 4.f) * (seen + hidden));
  if (from_behind) density *= LEAST_SEEN * facet.y / max(abs(dot(view, facet)), 1e-6f);
  if (!all(isfinite(facet)) || !isfinite(density)) {
    facet = lobe.normal;
    density = 1e30f;
  }
  const float3 ray = reflect(-view, facet);
  return float3(ray.x, abs(ray.y), ray.z);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_WATER_FACET_HLSLI_
