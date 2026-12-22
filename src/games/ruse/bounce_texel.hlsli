/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The s14 texel of the patched terrain and object shaders (ground_vbao.cs_5_0, rt_texels.cs_5_0): x what they multiply
// their ambient by, yzw what they add to it. They add in gamma 2.2, where a sum of two encoded lights is far brighter than
// the encoded sum of the lights: so yzw is what the ambient has to grow by for the two to add as light. Exact in shade. In
// the sun the game adds its sun in gamma too: the bounce comes out ((sun + ambient) / ambient)^1.2 times as strong (about 4
// at sun 1 and ambient 0.45), as the game's own ambient does. `ambient`: the game's (gamma 2.2); `light`: linear.
float4 BounceTexel(float occlusion, float3 light, float3 ambient) {
  const float3 kept = max(ambient * occlusion, 0.f);
  return float4(occlusion, max(pow(pow(kept, 2.2f) + max(light, 0.f), 1.f / 2.2f) - kept, 0.f));
}
