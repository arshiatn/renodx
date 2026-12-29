/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The next plain level of the sky filter's source: the mean of four texels by the solid angle each covers
// [NV: RTXPT 1.9.0 Rtxpt/Shaders/Lighting/Distant/EnvMapBaker.hlsl:249-291].
Texture2DArray<float4> t_level : register(t0);
RWTexture2DArray<float4> t_rw_level : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 texel : SV_DispatchThreadID)
{
  uint3 size;
  t_level.GetDimensions(size.x, size.y, size.z);
  float4 sum = 0.f;
  float weights = 0.f;
  [unroll]
  for (uint index = 0u; index < 4u; ++index)
  {
    const uint2 from = texel.xy * 2u + uint2(index & 1u, index >> 1u);
    const float2 place = (float2(from) + 0.5f) / float2(size.xy) * 2.f - 1.f;
    const float weight = pow(1.f + dot(place, place), -1.5f);
    sum += t_level.Load(int4(from, texel.z, 0)) * weight;
    weights += weight;
  }
  t_rw_level[texel] = sum / weights;
}
