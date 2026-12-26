/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's own decode of a light's kind byte (rt_scene.hlsli: LightLinear, LightReal) for lights 0..15 holding kinds 0..15.
// CONTROL_WHOLE_BYTE: the linear falloff read as the whole byte, as it was before the byte held more than one bit.
#include "../../src/games/twattila/dlaa_helper/rt_scene.hlsli"

RWStructuredBuffer<uint4> kinds : register(u0, space9);  // per light: LightLinear, LightReal

[numthreads(32, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
#if defined(CONTROL_WHOLE_BYTE)
  const bool falls_linearly = LightKind(id.x) == LIGHT_LINEAR;
#else
  const bool falls_linearly = LightLinear(id.x);
#endif
  kinds[id.x] = uint4(falls_linearly ? 1u : 0u, LightReal(id.x) ? 1u : 0u, 0u, 0u);
}
