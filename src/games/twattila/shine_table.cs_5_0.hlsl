/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The strength of a reflection filtered by roughness, for F0 x a + b (material_shine.hlsli MaterialShineOfFiltered): a and b by the
// view's cosine across and the roughness down, each the mean of 1,024 draws of GGX's distribution; made once a device (ssr_nvidia.hpp)
// [NV: RTXPT 1.9.0 Rtxpt/Lighting/Distant/BRDFLUTGenerator.hlsl:88-159, 64 x 64, RG16F: EnvMapBaker.cpp:212-221, :784-814]. Written new
// from her method: her files' licence allows no copy.
#include "./material_shine.hlsli"

RWTexture2D<float2> t_rw_table : register(u0);

static const uint DRAWS = 1024u;

[numthreads(8, 8, 1)]
void main(uint2 texel : SV_DispatchThreadID)
{
  uint2 size;
  t_rw_table.GetDimensions(size.x, size.y);
  if (any(texel >= size)) return;
  const float2 place = (float2(texel) + 0.5f) / float2(size);
  const float n_dot_v = place.x;
  const float alpha = place.y * place.y;
  const float3 view = float3(sqrt(1.f - n_dot_v * n_dot_v), 0.f, n_dot_v);
  // Schlick's form of Smith's masking, k = alpha / 2: a filtered light's, not a lamp's.
  const float k = 0.5f * alpha;
  float2 sum = 0.f;
  [loop]
  for (uint index = 0u; index < DRAWS; ++index)
  {
    const float3 facet = MaterialShineFacet(index, DRAWS, alpha * alpha, 1.f);
    const float v_dot_h = dot(view, facet);
    const float n_dot_l = 2.f * v_dot_h * facet.z - n_dot_v;
    if (n_dot_l <= 0.f) continue;
    const float seen = n_dot_v / (n_dot_v * (1.f - k) + k) * (n_dot_l / (n_dot_l * (1.f - k) + k));
    const float weight = seen * v_dot_h / (facet.z * n_dot_v + 0.0001f);
    const float rise = pow(max(1.f - v_dot_h, 0.f), 5.f);
    sum += float2(1.f - rise, rise) * weight;
  }
  t_rw_table[texel] = sum / float(DRAWS);
}
