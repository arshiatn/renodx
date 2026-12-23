/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The two pictures NEE-AT's late passes follow last frame's votes with (rt_neeat_host.hpp: t10, t11), at the render size.
// Depth: the view depth, 0 in the sky. RTXPT binds its depth buffer, near plane / view depth, and only its ratio to last
// frame's is read [NV: LightsBaker.hlsl:1731-1754], so the view depth gives the same test.
// Motion: from the pixel to where its surface was last frame, in pixels, without the jitter [NV: LightsBaker.hlsl:931-938;
// AdvancedSample.cpp:258 ScreenMotionVectors]: the game's (neeat_game_motion), else the camera's alone, for an add-on that sends none
// with the trace.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"

// Not u0 / u1, the votes' (rt_neeat.hlsli): the ray passes share one table.
RWTexture2D<float> neeat_depth : register(u2, space2);
RWTexture2D<float4> neeat_motion : register(u3, space2);
Texture2D<float2> render_motion : register(t16);
cbuffer NeeatInputs : register(b2) {
  uint neeat_game_motion;  // render_motion holds this frame's (dlaa_bridge.h RT_SCENE_TRACE_MOTION)
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= width || id.y >= height) return;
  const float4 position = positions[id.xy];
  float depth = 0.f;
  float2 motion = 0.f;
  if (position.w > 0.f) {
    depth = ClipOf(position.xyz, view_projection).w;
    if (neeat_game_motion != 0u) {
      motion = render_motion[id.xy];
    } else if (ClipOf(position.xyz, previous_view_projection).w > 0.f) {
      motion = UnshearedScreen(position.xyz, previous_view_projection) - UnshearedScreen(position.xyz, view_projection);
    }
  }
  neeat_depth[id.xy] = depth;
  neeat_motion[id.xy] = float4(motion, 0.f, 0.f);
}
