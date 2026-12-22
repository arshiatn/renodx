/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The two pictures NEE-AT's late passes follow last frame's votes with (rt_neeat_host.hpp: t10, t11), at the render size.
// Depth: the view depth, 0 in the sky. RTXPT binds its depth buffer, near plane / view depth, and only its ratio to last
// frame's is read [NV: LightsBaker.hlsl:1731-1754], so the view depth gives the same test.
// Motion: from the pixel to where the last trace's camera saw its surface, in pixels [NV: LightsBaker.hlsl:931-938].
// [OURS: the camera's motion only, as DiMotion (rt_rtxdi_bridge.hlsli): no helper pass reads the game's object motion yet
// (R-2381); RTXPT has the full motion.]
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"

// Not u0 / u1, the votes' (rt_neeat.hlsli): the ray passes share one table.
RWTexture2D<float> neeat_depth : register(u2, space2);
RWTexture2D<float4> neeat_motion : register(u3, space2);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= width || id.y >= height) return;
  const float4 position = positions[id.xy];
  float depth = 0.f;
  float2 motion = 0.f;
  if (position.w > 0.f) {
    depth = ClipOf(position.xyz, view_projection).w;
    const float4 clip = ClipOf(position.xyz, previous_view_projection);
    if (clip.w > 0.f) motion = (clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f) * float2(width, height) - 0.5f - float2(id.xy);
  }
  neeat_depth[id.xy] = depth;
  neeat_motion[id.xy] = float4(motion, 0.f, 0.f);
}
