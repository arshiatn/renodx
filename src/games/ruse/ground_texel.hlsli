/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The s14 texel of the patched terrain and object shaders (rt_texels.cs_5_0, ground_vbao.cs_5_0): x what they multiply
// their ambient by inside their gamma 2.2 sum, yzw the light, linear, they add to the finished colour before the haze.
// `form` (ray_tracing.hpp): 0 what the occlusion leaves of the ambient stays in that sum.
// 1, Keep the Game's Flat Light: what the occlusion takes of the ambient (all of it under the paths' sky) leaves the
// finished colour as light instead: final = shown + (new - old) [Debevec 1998, section 6]; that occlusion dims the ambient
// alone, as light [NV: KickstartRT_demo deferred_lighting_cs.hlsl:203].
// 2, Path-Traced: what the occlusion leaves of the ambient (all of it where no path answered, none of it under the paths'
// sky) goes in beside the paths' light, as light [NV: RTXGI-DDGI docs/Integration.md:117, Volume Blending: weight x
// irradiance + (1 - weight) x ambient, one sum]. In the gamma sum it would stand 1.4 to 2.3 times as bright as the ground beside it.
float4 GroundTexel(float occlusion, float3 light, float3 ambient, uint form) {
  const float3 ambient_light = pow(max(ambient, 0.f), 2.2f);
  if (form == 1u) return float4(1.f, light - (1.f - occlusion) * ambient_light);
  if (form == 2u) return float4(0.f, light + occlusion * ambient_light);
  return float4(occlusion, light);
}
