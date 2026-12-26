/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sun on what the game draws over its finished sun light (its battle water), from that surface's own place and triangle in the
// same frame: a late request (rt_d3d12.hpp Late; rt_request 5), after the game's last such draw [NV: RTXDI FullSample
// SceneRenderer.cpp:1133-1145, the see-through surfaces after the opaque picture; RTXPT PathTracerNEE.hlsli:200-206, light from the
// surface's own place]. All else is the ground's: masks, soft sun, noise, grass, smoke, start.
// Build (build.ps1): dxc -T cs_6_5 -D LATE_SURFACE, in rt_trace's variants of the sun's part. A plain .hlsl: the add-on's CMake glob
// builds every *.cs_6_5.hlsl here without the define.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_sun.hlsli"
#include "./rt_late_surface.hlsli"

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
  if (id.x >= width || id.y >= height) return;
  const LateSurface late = LateSurfaceAt(int2(id.xy));
  const float4 position = late.position;
  if (position.w <= 0.f) {  // none here: no ray; the tint stays as the add-on cleared it (alpha 0)
    visibility[id.xy] = 1.f;
    sun_rays[id.xy] = float2(1.f, 0.f);
    return;
  }
  const bool filtered = sun_cone > 0.f && (flags & RECONSTRUCTED) == 0u;
  const bool on_disk = sun_cone > 0.f && ((flags & NRD_SUN) != 0u || !filtered);
  SceneRayFlags();
  const bool near_grass = grass_shadow_range <= 0.f || position.w <= grass_shadow_range;
#define RT_SUN_PIXEL_BODY
#include "./rt_sun_pixel.hlsli"
#undef RT_SUN_PIXEL_BODY
}
