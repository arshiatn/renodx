/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The reflection pass's sky cube (its t4: R11G11B10F, 256 a side in battle; RGBA16F, 1024 a side on the campaign map), mip 0's six faces as
// an array view in the game's own format, into the helper's R16G16B16A16F faces, which the rays read where they meet nothing (as
// RTXPT Shaders/IntroSample/RTReflections.hlsl:96-101 reads its environment). R11G11B10F fits a half float exactly.
// a: how much of the bare sky is seen past the clouds (rt_path.hlsli SkyThroughFog lays the game's fog on that share alone) [NV:
// dx12_forest_ray_tracing cloud_density.h:643, :657: a cloud's cover goes beside its light, the haze lies behind it].
Texture2DArray<float4> faces : register(t0);
Texture2DArray<float> seen : register(t1);  // seen_kind 2: that share, by the game's cloud draws (rt_core.hpp SkyCover)
RWTexture2DArray<float4> copy : register(u0);
cbuffer constants : register(b0) {
  uint side;         // the copy's; its texture may be larger
  uint cube_side;    // the cube's own (0: `side`)
  uint first_slice;  // 0 the reflection pass's cube, 6 the one the game's fog reads
  uint seen_kind;    // 0 not known (the campaign map's picture): no fog on it, 1 all of the cube is sky, 2 `seen`
};

[numthreads(8, 8, 6)]
void main(uint3 id : SV_DispatchThreadID)
{
  if (any(id.xy >= side)) return;
  // A larger cube (the fog's 1024 a side in battle): each texel the mean of its block. A smaller one (the fog's on the campaign map is
  // 1 x 1): its texel there.
  const uint from = (cube_side != 0u) ? cube_side : side;
  const uint block = max(from / side, 1u);
  const uint2 first = (from >= side) ? (id.xy * block) : (id.xy * from / side);
  float3 sum = 0.f;
  for (uint texel = 0u; texel < block * block; ++texel) {
    sum += max(faces.Load(int4(first + uint2(texel % block, texel / block), id.z, 0)).rgb, 0.f);  // max: a NaN becomes 0 (rt_light_copy)
  }
  copy[uint3(id.xy, first_slice + id.z)] = float4(sum / float(block * block), (seen_kind == 2u) ? seen.Load(int4(id, 0)) : float(seen_kind));
}
