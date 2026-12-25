/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// BodyPlace's answer for each kept point (tests.cpp KeptPoints).
#define BODIES_SAME_SCENE true
#define BODIES_KNOWN true
#include "rt_body_place.hlsli"

StructuredBuffer<uint4> kept_points : register(t200);
RWStructuredBuffer<uint> answers_written : register(u200);

[numthreads(1, 1, 1)]
void main(uint thread : SV_DispatchThreadID) {
  float3 position;
  float3 normal;
  float area;
  uint record;
  answers_written[thread] = BodyPlace(kept_points[thread].xyz, false, position, normal, area, record) ? 1u : 0u;
}
