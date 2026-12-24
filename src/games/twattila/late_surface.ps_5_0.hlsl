/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A late surface for the helper's late request (late_light.hpp): its depth and its triangle's normal, turned toward the camera.
#include "./late_light.hlsli"

void main(float4 position : SV_Position, nointerpolation float3 normal : NORMAL, nointerpolation float3 vertex : TEXCOORD0,
          out float depth : SV_Target0, out float4 surface : SV_Target1)
{
  depth = position.z;
  // From the triangle's own vertex: one side for all its pixels.
  surface = float4(dot(normal, camera_position - vertex) < 0.f ? -normal : normal, 1.f);
}
