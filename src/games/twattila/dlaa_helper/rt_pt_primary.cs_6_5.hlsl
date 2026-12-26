/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The unified path tracing mode's primary kernel (unified_pt.md U2; rt_d3d12.hpp UNIFIED_KERNELS): at each render pixel
// the sun's next-event estimation at the first vertex (rt_sun_pixel.hlsli: the hybrid trace's sun block) and the local
// lights' tile list, exact bits and DI marks (rt_lights_pixel.hlsli: the hybrid rt_lights' LIGHTS_DI body).
// The same code as the hybrid's passes, so the same bytes out (W2). RT AO is off in the mode (route table): ambient 1 at
// every pixel, as rt_trace's AO-off tail leaves it; ambient_history untouched.
// The tile build is folded into this kernel. The torches' first pick is rt_di_initial's own pass after it, once the add-on has
// packed this frame's light surface (d_s8h_1207 2.5 / 10.5) [NV: RTXPT Rtxpt\RTXDI\RtxdiPass.cpp:380, Generate Initial Samples
// a pass of its own; its one-pass DI is "Not implemented", :370-376].
// Bit 30 of the settings' flags is the lights' LIGHT_GRADIENT_NOISE here (the helper sets it for this dispatch from
// RT_SCENE_LIGHT_GRADIENT_NOISE); the sun's part never reads it (rt_trace's PART_SUN stays in rt_trace).
// Build (build.ps1, RTXDI builds): -D LIGHTS_DI with the lights' permutations (TORCH_IRRADIANCE, TORCHES_IN_BOUNCE),
// each with its cs_6_9 OPACITY_MICROMAPS twin.
// Tests (CONTROL_PT_*, a control build; mode kernels only): CONTROL_PT_ORIGIN / CONTROL_PT_ORIGIN_FAR the sun's part
// from a position one ulp / 0.5 m off in x; rt_lights_pixel.hlsli's CONTROL_PT_TILE.
#define PT_PRIMARY
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_light_tiles.hlsli"
#include "./rt_sun.hlsli"
#include "./rt_lights.hlsli"

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint index : SV_GroupIndex) {
  fade_pixel = id.xy;
  // The sun's part (rt_trace main's, its sky branch without the profile's PART_SUN: the mode's sun slot times this
  // dispatch whole), in its own scope: the lights' text below declares its own `position`, `normal` and `planar`.
  if (id.x < width && id.y < height) {
#if defined(CONTROL_PT_ORIGIN) || defined(CONTROL_PT_ORIGIN_FAR)
    const float4 seen = positions[id.xy];
#if defined(CONTROL_PT_ORIGIN)
    const float4 position = float4(asfloat(asuint(seen.x) + 1u), seen.yzw);
#else
    const float4 position = float4(seen.x + 0.5f, seen.yzw);
#endif
#else
    const float4 position = positions[id.xy];
#endif
    const bool filtered = sun_cone > 0.f && (flags & RECONSTRUCTED) == 0u;
    const bool on_disk = sun_cone > 0.f && ((flags & NRD_SUN) != 0u || !filtered);
    if (position.w <= 0.f) {
      visibility[id.xy] = 1.f;
      if ((path_flags & PATH_TINT) != 0u) tint[id.xy] = 0.f;
      if (filtered) sun_rays[id.xy] = float2(1.f, 0.f);
    } else {
      SceneRayFlags();
      const bool near_grass = grass_shadow_range <= 0.f || position.w <= grass_shadow_range;
#define RT_SUN_PIXEL_BODY
#include "./rt_sun_pixel.hlsli"
#undef RT_SUN_PIXEL_BODY
    }
    ambient[id.xy] = 1.f;
  }
#define RT_LIGHTS_PIXEL_BODY
#include "./rt_lights_pixel.hlsli"
#undef RT_LIGHTS_PIXEL_BODY
}
