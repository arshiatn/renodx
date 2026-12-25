/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A frame's pushes on the water as quads, one an instance, into a picture laid by the window: texel = cell - origin.
#include "./wading_waves.hlsli"

StructuredBuffer<float4> places : register(t0);  // x and z in cells from the window's origin, the push

struct Push {
  float4 position : SV_Position;
  nointerpolation float3 place : TEXCOORD0;
};

Push main(uint vertex : SV_VertexID, uint instance : SV_InstanceID) {
  static const float2 CORNERS[6] = {{-1.f, -1.f}, {1.f, -1.f}, {-1.f, 1.f}, {-1.f, 1.f}, {1.f, -1.f}, {1.f, 1.f}};
  const float3 place = places[instance].xyz;
  // The dent ends at three radii.
  const float2 at = (place.xy + CORNERS[vertex] * (3.f * PUSH_RADIUS)) / size;
  Push push;
  push.position = float4(at.x * 2.f - 1.f, 1.f - at.y * 2.f, 0.f, 1.f);
  push.place = place;
  return push;
}
