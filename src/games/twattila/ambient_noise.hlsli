/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_AMBIENT_NOISE_HLSLI_
#define SRC_GAMES_TWATTILA_AMBIENT_NOISE_HLSLI_

// The ambient occlusion passes' noise and the steps it goes with (bitmask_ssao.hlsli; twwarhammer2/bitmask_ao.hlsli with
// AO_TILE_NOISE). The includer has its shared.h before (SI.ssao_frame).
#include "./noise.hlsli"

// The pass's noise (three numbers) as SI.ssao_frame asks (ao_pass.hpp Update; Shogun 2's addon.cpp): n < 0 white, of frame -n, for
// Ray Reconstruction [NV: DLSS-RR Integration Guide 3.5 Sampling and Noise: white noise or a high-quality hash, no sampling
// pattern shared across the screen]; 0 the tile, still; n > 0 the tile at turn n - 1 [NV: RTXPT IntroSampleCommon.hlsli:158-174,
// GTAOPass.hlsl:28, :86].
float3 AmbientNoise(uint2 pixel, float frame)
{
  if (frame < 0.f) return WhiteNoise(pixel, (uint)-frame);
  const uint turn = (uint)max(frame - 1.f, 0.f);
  float3 noise = TileNoise(pixel, turn);
  return noise;
}

// Where sample `step` of `steps` lies on the radius (0-1), `offset` (AmbientNoise's y) the part of its step before it. The
// tile's: at its even step's end, k / n [NV: RTXPT GTAOPass.hlsl:83-96], chosen against the path-traced truth (NR11 W1e,
// arm N-L). White noise's (Ray Reconstruction): XeGTAO's, its offset moved from step to step by 0.618034 (XeGTAO.hlsli:420
// stepBaseNoise, the R1 sequence) and the steps spaced t x t (XeGTAO.hlsli:427; the visibility bitmask's paper, Therrien
// et al. 2023 sec. 4: "exponential sample distribution"), as NR11's arm W that won under Ray Reconstruction (W2).
float AmbientStepAt(uint step, uint steps, uint slice, float offset)
{
  if (SI.ssao_frame < 0.f) {
    const float along = (step + frac(offset + 0.618034f * (step + slice * steps))) / steps;
    return along * along;
  }
  return (step + offset) / steps;
}

#endif  // SRC_GAMES_TWATTILA_AMBIENT_NOISE_HLSLI_
