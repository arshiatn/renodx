/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp: the share of the light each record lets through where a path meets it, by the paths' own function, or with REFERENCE
// by the reference's.
#if defined(REFERENCE)
#include "./rt_reference.hlsli"
#else
#include "./rt_path.hlsli"
#endif

RWStructuredBuffer<float> shares : register(u0, space7);

[numthreads(1, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
#if defined(REFERENCE)
  shares[id.x] = RefTransmittance(id.x);
#else
  shares[id.x] = SurfaceTransmittance(records[id.x].z >> 16);
#endif
}
