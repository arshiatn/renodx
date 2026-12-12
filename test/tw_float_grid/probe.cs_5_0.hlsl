/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tw_float_grid's GPU probe (gpu.cpp): per input, the f32tof16 the Light Bounce pin uses (BitmaskShPinned) and
// float_grid.hlsli's FloatGridRound on the f16 / float11 / float10 grids, as bits.
#include "../../src/games/twattila/float_grid.hlsli"

StructuredBuffer<float> inputs : register(t0);
RWStructuredBuffer<uint4> outputs : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  uint count;
  uint stride;
  inputs.GetDimensions(count, stride);
  if (id.x >= count) return;
  const float value = inputs[id.x];
  outputs[id.x] = uint4(f32tof16(value), asuint(FloatGridRound(value, FLOAT_GRID_HALF)),
                        asuint(FloatGridRound(value, 6.f)), asuint(FloatGridRound(value, 5.f)));
}
