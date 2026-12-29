/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The shading normal of a pixel for NRD: its IN_NORMAL (rt_nrd_front.hlsl) and the hemisphere its AO rays spread over
// (rt_trace.cs_6_5.hlsl, NRD_AO_HIT_DISTANCE), one form for both.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_NORMAL_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_NORMAL_HLSLI_

// ours: below this cosine to the depth's normal the G-buffer's is its triangle's other side (120 degrees or more).
static const float GUIDE_BEHIND = -0.5f;

// `guide`: the G-buffer's normal (0: none held); `depth_normal`: the depth's, which always faces the camera; `to_camera`:
// from the surface toward the camera, any length.
// NVIDIA turns the normal of a triangle seen from behind [NV: NRD-Sample RaytracingShared.hlsli:591, :614, :747, :767,
// sandbox 515d0d5]. The games' G-buffer normals are not turned: a sail, a flag or a leaf seen from behind holds its front's.
// The G-buffer holds no front-face bit, so the depth's normal stands for it [NV: vk_gltf_renderer get_hit.h.slang:145-146,
// :204-222], from GUIDE_BEHIND on: the games' grass
// holds the ground's up normal on upright blades, at about 90 degrees to the blade's own side and a little past it, and
// that normal turned round would point into the ground. A triangle seen from behind has its own side away from the camera:
// a guide that faces it is never turned, whatever the depth's normal says at an outline or on something thin.
float3 NrdNormal(float3 guide, float3 depth_normal, float3 to_camera) {
  if (dot(guide, guide) <= 0.5f) return depth_normal;
  const float3 normal = normalize(guide);
  return (dot(normal, depth_normal) < GUIDE_BEHIND && dot(normal, to_camera) < 0.f) ? -normal : normal;
}

#if defined(NRD_INCLUDED)
// What NRD's front divides a reflection with its material by and its finish multiplies it with again: NVIDIA's own factor [NV: NRD.hlsli
// NRD_MaterialFactors, never 0; NRD-Sample Composition.cs.hlsl:177-188]. One function, so both ends agree. `guide`: the lobe's normal
// (rt_reflect_normal.cs), 0: none, the lobe looks at the camera; `alpha`: the traced lobe's.
float3 NrdReflectionFactor(float3 guide, float3 to_camera, float3 f0, float alpha) {
  const float3 view = normalize(to_camera);
  float3 matte_factor;
  float3 shine_factor;
  NRD_MaterialFactors((dot(guide, guide) > 0.5f) ? normalize(guide) : view, view, 0.f, f0, sqrt(alpha), matte_factor, shine_factor);
  return shine_factor;
}
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_NORMAL_HLSLI_
