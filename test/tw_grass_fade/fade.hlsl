/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp: both copies of each grass patch asked as their passes ask. callers.hlsli is run.ps1's: STILL_COPY_STAYS (rt_place's words, of
// `position`) and SWAYING_COPY_STAYS (rt_compact's, of `origin`).
#include "rt_sway.hlsli"
#include "callers.hlsli"

struct Patch {
  float3 place;
  uint name;
};
StructuredBuffer<Patch> patches : register(t0);
RWStructuredBuffer<uint> kept : register(u0);
cbuffer Constants : register(b0) {
  float4 row3;
  float grass_range;
  uint sway_flags;
};

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const Patch one = patches[id.x];
  const float4 view_projection[4] = {row3, row3, row3, row3};
  const float4 sway_view[3] = {row3, row3, row3};
#if defined(FAULT_LIST_PLACE)
  // The distance stays; the place that the number is made of is the patch's place in this frame's list.
  const float3 position = float3(float(id.x), one.place.yz);
#elif defined(FAULT_OTHER_KEY)
  const float3 position = one.place + float3(7.f, 0.f, 0.f);
#else
  const float3 position = one.place;
#endif
#if defined(FAULT_LIST_PLACE)
  const float3 origin = position;
#else
  const float3 origin = one.place;
#endif
  kept[one.name] = ((STILL_COPY_STAYS) ? 1u : 0u) | ((SWAYING_COPY_STAYS) ? 2u : 0u);
}
