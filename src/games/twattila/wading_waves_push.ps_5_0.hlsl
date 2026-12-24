/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// One push on the water, added to the velocity of the cells around it (wading_waves.hlsli: RTX Remix's disturbance).
#include "./wading_waves.hlsli"

float main(float4 position : SV_Position, nointerpolation float3 place : TEXCOORD0) : SV_Target {
  const float2 offset = position.xy - place.xy;
  const float distance_squared = dot(offset, offset) / (PUSH_RADIUS * PUSH_RADIUS);
  if (distance_squared >= 9.f) return 0.f;
  // A dent with a rim of the same volume around it, a difference of Gaussians, keeps the mean height of the water.
  return -place.z * (exp(-2.f * distance_squared) - 0.25f * exp(-0.5f * distance_squared));
}
