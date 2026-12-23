/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Water Caustics, step 2 a: what each point of level `light_level`'s wave map does to the sun's light, and the
// footprints' draw (no instance where the level holds no water).
#include "./water_light.hlsli"

Texture2DArray<float4> wave_map : register(t0);
// xy: a metre of depth moves the landed place by; z: the light it brings; w: 1 water, 0 none (level water: LightBrought). Its mips are made next.
RWTexture2DArray<float4> bend_out : register(u0);
RWByteAddressBuffer draw_arguments : register(u1);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const float4 mean = wave_map.Load(int4(0, 0, light_level, WATER_LIGHT_LAST_MIP));
  if (all(id.xy == 0u)) {
    draw_arguments.Store4(16u * light_level, uint4(6u * WATER_LIGHT_POINTS * WATER_LIGHT_POINTS, (mean.w > 0.f) ? light_slice : 0u, 0u, 0u));
  }
  const float4 wave = wave_map.Load(int4(id.xy, light_level, 0));
  // No water drawn there: level water, so nothing beside the drawn water turns dark.
  float4 bend = (float4)0.f;
  if (wave.w > 0.f && mean.w > 0.f) {
    const float3 light = LightThrough(WaveNormal(wave));
    bend = float4(light.xy - LightThrough(WaveNormal(mean)).xy, light.z, 1.f);
  }
  bend_out[uint3(id.xy, light_level)] = bend;
}
