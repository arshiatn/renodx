/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp D4: nrd/reblur_temporal.hlsli's four loads against the card's own gather, both ways NRD asks for it, for every place of a
// footprint from six texels before the texture to nine past it. Included with NRD's shaders and the folder of the file under test.
#include "reblur_temporal_specular.hlsl"

RWTexture2D<uint> counts : register(u7);  // x 0: places where a number differs, 1: places looked at

[numthreads(8, 8, 1)]
void loads(uint3 id : SV_DispatchThreadID) {
  float2 size;
  whole_history.GetDimensions(size.x, size.y);
  const float2 origin = float2(id.xy) - 6.0;
  // As NRD makes them: between the footprint's texels (its bilinear reads), and one texel's corner (its 4 x 4 reads).
  const float2 between = (origin + 1.0) * (1.0 / size);
  const float2 corner = origin * (1.0 / size);
  const bool same = all(whole_history.GatherRed(gNearestClamp, between) == gPrev_InternalData.GatherRed(gNearestClamp, between))
                    && all(whole_history.GatherRed(gNearestClamp, corner, int2(1, 1)) == gPrev_InternalData.GatherRed(gNearestClamp, corner, int2(1, 1)))
                    && all(whole_history.GatherRed(gNearestClamp, corner, int2(3, 1)) == gPrev_InternalData.GatherRed(gNearestClamp, corner, int2(3, 1)))
                    && all(whole_history.GatherRed(gNearestClamp, corner, int2(1, 3)) == gPrev_InternalData.GatherRed(gNearestClamp, corner, int2(1, 3)))
                    && all(whole_history.GatherRed(gNearestClamp, corner, int2(3, 3)) == gPrev_InternalData.GatherRed(gNearestClamp, corner, int2(3, 3)));
  InterlockedAdd(counts[uint2(0, 0)], same ? 0u : 1u);
  InterlockedAdd(counts[uint2(1, 0)], 1u);
}
