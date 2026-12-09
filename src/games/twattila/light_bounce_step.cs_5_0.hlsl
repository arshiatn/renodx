/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce step readout (test only: light_bounce.hpp step_readout, d_r907_1209 10.6 / 10.13): the light's sum over
// each 64 x 64 tile (u0, one texel a tile; 16 x 16 threads a group, 4 x 4 texels each, then a tree in groupshared) in
// 32-bit float, read back and added in double on the CPU: the exact mean, whatever the light's own format. Attila's
// alone (the readout is compiled only where embed has it).
Texture2D<float4> light : register(t0);
RWTexture2D<float4> sums : register(u0);

groupshared float3 partial[256];

[numthreads(16, 16, 1)]
void main(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID, uint index : SV_GroupIndex) {
  uint2 size;
  light.GetDimensions(size.x, size.y);
  const uint2 corner = group.xy * 64u + thread.xy * 4u;
  float3 sum = 0.f;
  for (uint y = 0u; y < 4u; ++y) {
    for (uint x = 0u; x < 4u; ++x) {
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
  for (uint stride = 128u; stride > 0u; stride >>= 1u) {
    if (index < stride) {
      partial[index] += partial[index + stride];
    }
    GroupMemoryBarrierWithGroupSync();
  }
  if (index == 0u) {
    sums[group.xy] = float4(partial[0], 0.f);
  }
}
