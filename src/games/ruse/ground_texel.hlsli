/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The s14 texel of the patched terrain and object shaders (rt_texels.cs_5_0, ground_vbao.cs_5_0): x what they multiply
// their ambient by inside their gamma 2.2 sum, yzw the light, linear, they add to the finished colour before the haze.
// `flat_light`, Keep the Game's Flat Light: what the occlusion takes of the ambient (all of it under the paths' sky) leaves
// the finished colour as light instead: final = shown + (new - old) [Debevec 1998, section 6]; that occlusion dims the
// ambient alone, as light [NV: KickstartRT_demo deferred_lighting_cs.hlsl:203].
float4 GroundTexel(float occlusion, float3 light, float3 ambient, bool flat_light) {
  if (!flat_light) return float4(occlusion, light);
  return float4(1.f, light - (1.f - occlusion) * pow(max(ambient, 0.f), 2.2f));
}
