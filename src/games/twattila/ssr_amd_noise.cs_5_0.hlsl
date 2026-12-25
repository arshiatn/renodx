/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// AMD's screen-space reflections (ssr_amd.hlsli): this frame's 128 x 128 random pairs [ffx_sssr_prepare_blue_noise_texture.h].
#include "./ssr_amd.hlsli"

Texture2D<uint2> t_scrambling : register(t0);  // ffx_sssr_blue_noise.h
RWTexture2D<unorm float2> t_rw_noise : register(u0);

// The table's first two dimensions are kept, one texel a pixel.
uint FFX_SSSR_GetScramblingTile(uint3 place)
{
  const uint index = place.y * 512u + place.x;
  const uint2 keys = t_scrambling.Load(int3((index / 8u) % 128u, index / 1024u, 0));
  return ((index % 8u) == 0u) ? keys.x : keys.y;
}

// Of "an Owen-scrambled Sobol sequence of 256 samples of 256 dimensions" the first sample's first two [the SDK's
// samplerBlueNoiseErrorDistribution_128x128_OptimizedFor_2d2d2d2d_1spp.cpp], the only ones asked for.
uint FFX_SSSR_GetSobolSample(uint3 place)
{
  return (place.x == 0u) ? 32u : 226u;
}

void FFX_SSSR_StoreBlueNoiseSample(uint2 pixel, float2 value)
{
  t_rw_noise[pixel] = value;
}

#include "./ffx_sssr/ffx_sssr_prepare_blue_noise_texture.h"

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  PrepareBlueNoiseTexture(pixel);
}
