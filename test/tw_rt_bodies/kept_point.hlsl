/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// For each kept point (tests.cpp KeptPoints) BodyPlace's answer, and in the second bit AlphaPasses' for a ray that meets it there.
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
  const uint3 kept = kept_points[thread].xyz;
  const bool there = BodyPlace(kept, false, position, normal, area, record);
  answers_written[thread] = (there ? 1u : 0u) | (AlphaPasses(record, kept.y, float2(kept.z & 0xFFFFu, kept.z >> 16) / 65535.f, kept_points[thread].w, 0.f, 0.f) ? 2u : 0u);
}
