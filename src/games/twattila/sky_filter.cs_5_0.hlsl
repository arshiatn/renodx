/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// One level of the filtered sky (sky_filter.hlsli): the mean of the source over the lobe of its roughness, seen head on, by 64 draws of
// GGX's distribution, each from a plain level as coarse as the draw is rare [NV: RTXPT 1.9.0 CubemapProcessing.hlsl:97-157: the last
// tenth of the lobe left out, a draw at most 4 x the light round the mirror's direction].
#include "./sky_filter.hlsli"

TextureCube<float4> t_source : register(t0);  // sky_filter_hold, its plain levels down to 8 x 8 a face [NV: EnvMapBaker.cpp:310]
SamplerState s_linear_clamp : register(s0);
RWTexture2DArray<float4> t_rw_filtered : register(u0);

static const float PI = 3.14159265358979f;
static const uint DRAWS = 64u;
static const float COARSEST = 5.f;  // the source's last level

[numthreads(8, 8, 1)]
void main(uint3 texel : SV_DispatchThreadID)
{
  uint3 size;
  t_rw_filtered.GetDimensions(size.x, size.y, size.z);
  if (any(texel.xy >= size.xy)) return;
  uint2 source_size;
  t_source.GetDimensions(source_size.x, source_size.y);
  const float level = float(firstbithigh(source_size.x / size.x));
  const float alpha = (level / SKY_LAST_LEVEL) * (level / SKY_LAST_LEVEL);
  const float alpha_squared = alpha * alpha;
  const float3 normal = normalize(CubeDirection(texel.z, (float2(texel.xy) + 0.5f) / float2(size.xy)));
  // Duff et al. 2017, "Building an Orthonormal Basis, Revisited".
  const float side = (normal.z >= 0.f) ? 1.f : -1.f;
  const float a = -1.f / (side + normal.z);
  const float b = normal.x * normal.y * a;
  const float3 tangent = float3(1.f + side * normal.x * normal.x * a, side * b, -side * normal.x);
  const float3 bitangent = float3(b, side + normal.y * normal.y * a, -normal.y);
  // The limit on the sky's light alone: mixed with the map's share it would dim whatever mirrors downward. Hers knows the ground's light
  // there [OURS OP-670: the share is taken out on both sides].
  const float4 around = t_source.SampleLevel(s_linear_clamp, normal, COARSEST);
  const float3 most = 4.f * around.rgb / max(1.f - around.a, 0.001f);
  float4 sum = 0.f;
  float weights = 0.f;
  [loop]
  for (uint index = 0u; index < DRAWS; ++index)
  {
    const float angle = 2.f * PI * float(index) / float(DRAWS);
    const float rank = float(reversebits(index)) * 2.3283064365386963e-10f * 0.9f;
    const float cosine = sqrt((1.f - rank) / (1.f + (alpha_squared - 1.f) * rank));
    const float sine = sqrt(1.f - cosine * cosine);
    // The half vector (cos angle x sine, sin angle x sine, cosine) mirrors the normal.
    const float3 way = float3(cos(angle) * sine, sin(angle) * sine, cosine) * (2.f * cosine) - float3(0.f, 0.f, 1.f);
    if (way.z <= 0.f) continue;
    const float spread = cosine * cosine * (alpha_squared - 1.f) + 1.f;
    const float density = alpha_squared / max(PI * spread * spread, 0.0001f);
    // A draw's solid angle over a texel's: the level whose texel is as large.
    const float solid = (4.f * PI / (float(DRAWS) * density + 0.0001f)) / (4.f * PI / (6.f * float(source_size.x) * float(source_size.x)));
    float4 drawn = t_source.SampleLevel(s_linear_clamp, way.x * tangent + way.y * bitangent + way.z * normal, clamp(0.5f * log2(solid), 0.f, level));
    drawn.rgb = min(drawn.rgb, most * (1.f - drawn.a));
    sum += drawn * way.z;
    weights += way.z;
  }
  t_rw_filtered[texel] = sum / weights;
}
