/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce step readout (test only: light_bounce.hpp step_readout, d_r907_1209 10.6 / 10.13): the light's sum over
// each tile (u0, one texel a tile; a group of threads, each summing its texels, then a tree in groupshared) in
// 32-bit float, read back and added in double on the CPU: the exact mean, whatever the light's own format. Attila's
// alone (the readout is compiled only where embed has it).
// A tile: STEP_THREADS x STEP_THREADS threads, STEP_TEXELS x STEP_TEXELS texels each (light_bounce.hpp STEP_TILE, held
// equal by run.ps1's R-907 bar).
#define STEP_THREADS 16
#define STEP_TEXELS 4

Texture2D<float4> light : register(t0);
RWTexture2D<float4> sums : register(u0);

groupshared float3 partial[STEP_THREADS * STEP_THREADS];

[numthreads(STEP_THREADS, STEP_THREADS, 1)]
void main(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID, uint index : SV_GroupIndex) {
  uint2 size;
  light.GetDimensions(size.x, size.y);
  const uint2 corner = (group.xy * (STEP_THREADS * STEP_TEXELS)) + (thread.xy * STEP_TEXELS);
  float3 sum = 0.f;
  for (uint y = 0u; y < STEP_TEXELS; ++y) {
    for (uint x = 0u; x < STEP_TEXELS; ++x) {
      const uint2 texel = corner + uint2(x, y);
      [branch]
      if (all(texel < size)) {
        sum += light.Load(int3(texel, 0)).rgb;
      }
    }
  }
  partial[index] = sum;
  GroupMemoryBarrierWithGroupSync();
  [unroll]
  for (uint stride = (STEP_THREADS * STEP_THREADS) / 2u; stride > 0u; stride >>= 1u) {
    if (index < stride) {
      partial[index] += partial[index + stride];
    }
    GroupMemoryBarrierWithGroupSync();
  }
  if (index == 0u) {
    sums[group.xy] = float4(partial[0], 0.f);
  }
}
