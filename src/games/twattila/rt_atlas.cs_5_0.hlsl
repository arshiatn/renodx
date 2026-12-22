/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Total War ray tracing (rt_scene.hpp): a leaf material's opacity mask (its diffuse map's alpha or another channel, any format) into a
// slice of the atlas the helper tests ray hits against (dlaa_bridge.h RT_ATLAS_SIZE square, bilinear from the mip
// nearest that size, wrapping as the leaves sample).
Texture2D<float4> source : register(t0);
SamplerState linear_wrap : register(s0);
RWTexture2DArray<unorm float> atlas : register(u0);

cbuffer rt_atlas : register(b0)
{
  uint slice;
  float mip;
  uint size;
  uint channel;  // of the texture: 3 alpha; + 4: `limit` holds its cut-off
}

// The game's own cut-off (Runtime's AtlasLimit; RTXPT: a material's alphaCutoff): its shader drops `factor x mask + offset` below 0.
Buffer<uint4> limit : register(t1);
#include "./rt_steps.hlsli"

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  if (any(id.xy >= size)) return;
  const float2 uv = (float2(id.xy) + 0.5f) / (float)size;
  float mask = source.SampleLevel(linear_wrap, uv, mip)[channel & 3u];
  if ((channel & 4u) != 0u) {
    float values[MAX_STEPS];
    TakeSteps(limit, 1u, limit[0].x, limit, 1u + MAX_STEPS / 2u, values);
    float factor = values[min(limit[0].y, MAX_STEPS - 1u)];
    float at = -values[min(limit[0].z, MAX_STEPS - 1u)] / factor;
    // One that would drop everything is a constant not set yet: the game's one cut-off.
    if (factor == 0.f || !isfinite(at) || (factor > 0.f ? at > 1.f : at < 0.f)) {
      factor = 1.f;
      at = asfloat(limit[0].w);
    }
    // Moved in one straight line so that the cut-off lies at the helper's 0.5: a filtered mask crosses it at the same place.
    mask = saturate(0.5f + (mask - at) * sign(factor) * 0.5f / max(max(at, 1.f - at), 0.5f));
  }
  atlas[uint3(id.xy, slice)] = mask;
}
