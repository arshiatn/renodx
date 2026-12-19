/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_NOISE_HLSLI_
#define SRC_GAMES_TWATTILA_NOISE_HLSLI_

// The screen-space passes' noise: a 4 x 4 tile with 6 turns for the ambient occlusion's own filter and history
// (ao_denoise.hlsli), white noise for Ray Reconstruction. Test: test/tw_ao_denoise B1.

// pcg3d (Jarzynski and Olano 2020, "Hash Functions for GPU Rendering", JCGT 9(3)): three 32-bit values from three; the
// helper's paths use its pcg4d (dlaa_helper/rt_scene.hlsli Pcg4d).
uint3 Pcg3d(uint3 value) {
  value = value * 1664525u + 1013904223u;
  value.x += value.y * value.z;
  value.y += value.z * value.x;
  value.z += value.x * value.y;
  value ^= value >> 16u;
  value.x += value.y * value.z;
  value.y += value.z * value.x;
  value.z += value.x * value.y;
  return value;
}

// Three values (0-1, below 1) that no pixel and no frame shares with its neighbours [NV: DLSS-RR Integration Guide 3.5:
// inputs with minimal correlation in space and time, white noise or a high-quality hash].
float3 WhiteNoise(uint2 pixel, uint frame) {
  return (Pcg3d(uint3(pixel, frame)) >> 8u) * exp2(-24.f);
}

// GTAO's tile (Jimenez et al. 2016 p. 5-6; [NV: RTXPT IntroSampleCommon.hlsli:158-174 AO_SpatialDirection]): 16 directions
// in every 4 x 4 pixels, which the 4 x 4 filter sums, and 6 turns between two of them over the frames (`turn`), which the
// history sums. x: the direction (0-1 of the half circle). y: where a step's sample lies in it, 1 its end: sample k of n
// at k / n in every pixel [NV: RTXPT GTAOPass.hlsl:83-96]. z [OURS: GTAO has one noise number; the sectors' edges and
// Auto Thickness need another]: the tile's index with its bits reversed, so 16 different values a tile and the same 6
// turns: the filter's and the history's sums stay exact.
static const uint TILE_TURNS = 6u;

float3 TileNoise(uint2 pixel, uint turn) {
  const uint index = 4u * (pixel.y & 3u) + (pixel.x & 3u);
  const float turned = float(turn % TILE_TURNS);
  return float3((index + turned / TILE_TURNS) / 16.f, 1.f, ((reversebits(index) >> 28u) + (turned + 0.5f) / TILE_TURNS) / 16.f);
}

#endif  // SRC_GAMES_TWATTILA_NOISE_HLSLI_
