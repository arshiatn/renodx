/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// W-L3 (designs/d_r1639_1217.md 6.1): the helper's own decode of a light's bridge v38 kind word (rt_scene.hlsli's
// LightLinear; with W_L3_LOWDEF its LightLowDef at each model) for lights 0..7 holding kinds 0..7, and with W_L3_SURFACE
// the light surface's w decode (tw_point_light.hlsli's TwSurfaceModel / TwSurfaceSsao) of tests.cpp's words. tests.cpp
// builds the three forms one by one; one that does not build is that part's failed gate.
#include "../../src/games/twattila/tw_point_light.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_scene.hlsli"

StructuredBuffer<uint> words : register(t0, space9);
RWStructuredBuffer<uint4> kinds : register(u0, space9);    // per light: LightLinear, LightLowDef slm, skin
RWStructuredBuffer<uint2> surface : register(u1, space9);  // per word: the model, the SSAO's bits

[numthreads(32, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint4 kind = uint4(LightLinear(id.x) ? 1u : 0u, 0u, 0u, 0u);
#if defined(W_L3_LOWDEF)
  kind.y = LightLowDef(id.x, TW_POINT_LIGHT_SLM) ? 1u : 0u;
  kind.z = LightLowDef(id.x, TW_POINT_LIGHT_SKIN) ? 1u : 0u;
#endif
  kinds[id.x] = kind;
#if defined(W_L3_SURFACE)
  surface[id.x] = uint2(TwSurfaceModel(words[id.x]), asuint(TwSurfaceSsao(words[id.x])));
#else
  surface[id.x] = uint2(words[id.x], 0u);
#endif
}
