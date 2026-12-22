/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * NrdWeyl2D is NVIDIA MathLib's Sequence::Weyl2D (ml.hlsli:1715-1716, ML_VERSION 11), Copyright (c) 2021 NVIDIA CORPORATION,
 * MIT License.
 */

// NRD-Sample's blue noise for the rays NRD's occlusion denoisers take (rt_trace.cs_6_5.hlsl's AO; rt_nrd_sampler.hlsli takes
// NrdWeyl2D). Needs `sun_blue_noise` and `frame` declared before it.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_BLUE_NOISE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_BLUE_NOISE_HLSLI_

// R2's steps from the offset `p`.
static float2 NrdWeyl2D(float2 p, uint n) {
  return frac(p + float2(float(n * 12664745u), float(n * 9560333u)) / 16777216.f);
}

// The two numbers of the first ray of path `path` at `cell`: blue noise, "a must for REBLUR-based Ambient and Specular
// Occlusion denoisers" [NV: NRD README.md:903], in NRD-Sample's form: 8 frames for occlusion, the pixel moved by the bounce
// (1), the screen-constant shifts by the path and the bounce [NV: RaytracingShared.hlsli:1059-1066, sandbox 515d0d5;
// Shared.hlsli:47 has it on for the occlusion builds]. [OURS: Falcor's masks, as SIGMA's (rt_sun_pixel.hlsli: their licence,
// the 8-bit values as bin centres), NVIDIA's tables are another file's; without them (null) `otherwise`.]
float2 NrdOcclusionNoise(uint2 cell, uint path, float2 otherwise) {
  uint mask_width, mask_height, mask_slices;
  sun_blue_noise.GetDimensions(mask_width, mask_height, mask_slices);
  if (mask_width == 0u) return otherwise;
#if defined(NOISE_SEED_TERM)
  const uint3 texel = uint3((cell + 1u + noise_seed * uint2(37u, 61u)) & 127u, (frame + noise_seed) & 7u);
#else
  const uint3 texel = uint3((cell + 1u) & 127u, frame & 7u);
#endif
  return frac(sun_blue_noise[texel] * (255.f / 256.f) + (0.5f / 256.f) + NrdWeyl2D(rsqrt(float2(5.f, 7.f)), path)
              + NrdWeyl2D(rsqrt(float2(11.f, 13.f)), 1u));
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_BLUE_NOISE_HLSLI_
