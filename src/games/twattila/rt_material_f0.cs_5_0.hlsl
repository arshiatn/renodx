/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The hit materials' one-frame log (rt_material_log.hpp): the game's F0 (its light's: the gloss map's green, the reflectance,
// times the specular colour) of one pair of maps at 64 x 64 UVs, the largest of its three channels, counted in 16 bins.
Texture2D<float4> gloss : register(t0);
Texture2D<float4> specular_colour : register(t1);
SamplerState nearest : register(s0);
RWByteAddressBuffer histogram : register(u0);  // 16 counts a pair

cbuffer pair : register(b0)
{
  uint pair_row;
}

// The bins' upper edges but the last one's (rt_material_log.hpp F0_EDGES): 0.04 is RTXPT's floor.
static const float EDGES[15] = {0.005f, 0.01f, 0.02f, 0.03f, 0.04f, 0.05f, 0.06f, 0.07f, 0.08f, 0.1f, 0.15f, 0.2f, 0.3f, 0.5f, 0.8f};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  const float2 uv = (id.xy + 0.5f) / 64.f;
  const float3 colour = specular_colour.SampleLevel(nearest, uv, 0.f).rgb;
  const float f0 = gloss.SampleLevel(nearest, uv, 0.f).y * max(max(colour.r, colour.g), colour.b);
  uint bin = 0;
  [unroll]
  for (uint i = 0; i < 15; ++i) bin += (f0 >= EDGES[i]) ? 1 : 0;
  histogram.InterlockedAdd((pair_row * 64) + (bin * 4), 1);
}
