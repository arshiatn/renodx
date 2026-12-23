/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's screen-space reflections (ssr_nvidia.hpp), each further level of their depth pyramid: the nearest (the largest
// 1 / view depth) of 2 x 2 texels of the level before (t0). An odd last row or column falls away [NV: RTXPT
// IntroSample/SSRPasses.hlsl:97-104, :130-140; there one dispatch with wave functions, which cs_5_0 has not].
// SSR_NEAREST: AMD's pyramid, of the depth itself (ssr_amd_depth_down.cs).
#ifndef SSR_NEAREST
#define SSR_NEAREST(a, b) max(a, b)
#endif

Texture2D<float> t_previous : register(t0);
RWTexture2D<float> t_rw_level : register(u0);

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  uint2 size;
  t_rw_level.GetDimensions(size.x, size.y);
  if (any(pixel >= size)) return;
  const int2 first = int2(pixel) * 2;
  // One past a level one texel wide reads 0, the farthest.
  t_rw_level[pixel] = SSR_NEAREST(SSR_NEAREST(t_previous.Load(int3(first, 0)), t_previous.Load(int3(first + int2(1, 0), 0))),
                                  SSR_NEAREST(t_previous.Load(int3(first + int2(0, 1), 0)), t_previous.Load(int3(first + int2(1, 1), 0))));
}
