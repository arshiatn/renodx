/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sky filter's source (sky_filter.hlsli): the game's cube as its reflection pass reads it, held at the horizon (its faces are black
// a few rows below) x what the pass leaves of it there; the rest, the sunlit map's share, in a. Always of the cube's level 0: its
// further levels hold that black and are up to 7 % too dark. A cube larger than 256: the mean of all its texels under one of ours, by
// linear reads between four of them.
#include "./sky_filter.hlsli"

TextureCube<float4> t_cube : register(t0);
SamplerState s_linear_clamp : register(s0);
RWTexture2DArray<float4> t_rw_held : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 texel : SV_DispatchThreadID)
{
  uint2 cube_size;
  t_cube.GetDimensions(cube_size.x, cube_size.y);
  uint3 size;
  t_rw_held.GetDimensions(size.x, size.y, size.z);
  const uint reads = max(cube_size.x / (size.x * 2u), 1u);
  float4 sum = 0.f;
  [loop]
  for (uint index = 0u; index < reads * reads; ++index)
  {
    const float2 part = (float2(index % reads, index / reads) + 0.5f) / float(reads);
    const float3 direction = normalize(CubeDirection(texel.z, (float2(texel.xy) + part) / float2(size.xy)));
    const float ground = saturate(-direction.y);
    // max, min: a not-a-number or an infinity of the game's would spread through every level.
    const float3 sky = min(max(t_cube.SampleLevel(s_linear_clamp, float3(direction.x, max(direction.y, 0.f), direction.z), 0.f).rgb, 0.f), 65504.f);
    sum += float4(sky * (1.f - ground), ground);
  }
  t_rw_held[texel] = sum / float(reads * reads);
}
