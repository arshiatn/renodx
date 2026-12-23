/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's screen-space reflections (ssr_nvidia.hlsli), each further level of the reflections' chain: 3 x 3 texels (1 2 1) of
// the level before (t0), the light weighed by its confidence [NV: RTXPT IntroSample/SSRPasses.hlsl:629-667].
// [OURS OP-237: hers also cuts the light to 0 .. 1, her sample's range; the game's light buffer goes past 1: at least 0 alone]
Texture2D<float4> t_previous : register(t0);
SamplerState s_linear_clamp : register(s0);
RWTexture2D<float4> t_rw_level : register(u0);

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  uint2 size;
  t_rw_level.GetDimensions(size.x, size.y);
  if (any(pixel >= size)) return;
  uint2 previous_size;
  t_previous.GetDimensions(previous_size.x, previous_size.y);
  const float2 uv = (float2(pixel) + 0.5f) / size;
  float4 sum = 0.f;
  [unroll]
  for (int y = -1; y <= 1; ++y)
  {
    [unroll]
    for (int x = -1; x <= 1; ++x)
    {
      const float4 tap = t_previous.SampleLevel(s_linear_clamp, uv + float2(x, y) / previous_size, 0.f);
      sum += float4(max(tap.rgb, 0.f) * tap.a, tap.a) * ((2 - abs(x)) * (2 - abs(y)));
    }
  }
  t_rw_level[pixel] = float4((sum.a > 0.f) ? (sum.rgb / sum.a) : 0.f, sum.a / 16.f);
}
