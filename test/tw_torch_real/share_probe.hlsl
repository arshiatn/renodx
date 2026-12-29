/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What a surface's shine leaves of a torch's and of the sky's matte light (rt_di_shade.hlsl DiMatteLeft, its build with LOBE_SHARES) on tests.cpp's
// surfaces, part 8. A fault's build takes a changed copy of the file (SHADE_FILE).
#define LOBE_SHARES
#if !defined(SHADE_FILE)
#define SHADE_FILE "../../src/games/twattila/dlaa_helper/rt_di_shade.hlsl"
#endif
#define main DiShadeMain  // not this probe's
#include SHADE_FILE
#undef main

// Three a case: the surface's place, its triangle's normal, the way toward the light, whose fourth is 1 for a torch's.
StructuredBuffer<float4> cases : register(t0, space9);
StructuredBuffer<uint4> texels : register(t1, space9);
RWStructuredBuffer<float4> results : register(u0, space9);

[numthreads(64, 1, 1)]
void Share(uint3 id : SV_DispatchThreadID) {
  uint count, stride;
  texels.GetDimensions(count, stride);
  if (id.x >= count) return;
  RAB_Surface surface = (RAB_Surface)0;
  surface.texel = texels[id.x];
  surface.position = cases[id.x * 3u].xyz;
  surface.depth = 1.f;
  surface.normal = normalize(float3(surface.texel.x & 0xFFu, (surface.texel.x >> 8u) & 0xFFu, (surface.texel.x >> 16u) & 0xFFu) * (2.f / 255.f) - 1.f);
  surface.face.normal = cases[id.x * 3u + 1u].xyz;
  const float4 toward = cases[id.x * 3u + 2u];
  results[id.x] = float4(DiMatteLeft(uint2(0u, 0u), surface, toward.xyz, toward.w != 0.f), 0.f);
}
