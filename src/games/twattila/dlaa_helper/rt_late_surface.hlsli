/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The late surfaces (bridge rt_late_depth, rt_late_surface): what the game drew over the finished sun light, by the add-on's own
// draw of it in the same frame. A late request (rt_request 5) traces from here in place of `positions` and the depth's normal.
// After rt_scene.hlsli and rt_camera.hlsli, in builds with LATE_SURFACE.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LATE_SURFACE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LATE_SURFACE_HLSLI_

Texture2D<float> late_depth : register(t25);     // SV_Position.z
Texture2D<float4> late_surface : register(t26);  // xyz the triangle's normal, world, toward the camera; w 0: none here

// `late_layer` (dlaa_bridge.h RT_LATE_*): 0 water, 1 solid things (ropes, nets, sail edges). Neither stands in the ray tracing structure:
// the game draws both after the frame's trace (rt_core.hpp Capture), so they take shadows and cast none, as in the game's own shadow map.
static const uint LATE_SOLID = 1u;

struct LateSurface {
  float4 position;  // as `positions`: from this frame's eye, w metres to the camera (0: no late surface)
  float3 normal;
};

// A place on the camera's way through `at` (pixels) at `depth`: rt_positions.cs_5_0.hlsl's sums and rows, so that a late
// surface and the ground stand in one space.
float3 LatePlace(float2 at, float depth) {
  float2 extent = float2(width, height);
#if defined(CONTROL_LATE_TEXTURE_SIZE)  // tests' planted fault: the textures' size, not the view's (tw_late_sun view=2560 must fail)
  late_depth.GetDimensions(extent.x, extent.y);
#endif
  const float2 ndc = at / extent * float2(2.f, -2.f) + float2(-1.f, 1.f);
  const float4 clip = float4(ndc, (eye.w != 0.f) ? depth - 1.f : depth, 1.f);
  const float4 along = float4(dot(late_unproject[0], clip), dot(late_unproject[1], clip), dot(late_unproject[2], clip), dot(late_unproject[3], clip));
  return along.xyz * (1.f / along.w);
}

LateSurface LateSurfaceAt(int2 pixel) {
  LateSurface surface;
  const float4 drawn = late_surface[pixel];
  surface.normal = drawn.xyz;
  surface.position = 0.f;
  if (drawn.w > 0.f) {
    const float3 place = LatePlace(float2(pixel) + 0.5f, late_depth[pixel]);
    surface.position = float4(place, length(place - sun[uint2(1, 0)].xyz));
  }
  return surface;
}

// Several rays a pixel: from the pixel's place to where the camera's way through its `spot` (-0.5 to 0.5 each) meets the
// triangle's plane. A plane seen so edge-on that this lies nowhere near: none.
float3 LateSpot(int2 pixel, LateSurface surface, float2 spot) {
  const float3 camera = sun[uint2(1, 0)].xyz;
  const float3 way = LatePlace(float2(pixel) + 0.5f + spot, late_depth[pixel]) - camera;
  const float share = dot(surface.normal, surface.position.xyz - camera) / dot(surface.normal, way);
  return (share > 0.5f && share < 2.f) ? camera + way * share - surface.position.xyz : 0.f;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LATE_SURFACE_HLSLI_
