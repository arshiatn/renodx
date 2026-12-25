/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The camera's motion of a surface the game draws after its motion fill (object_motion.hpp LATE_SURFACE_PS: lava), drawn again where it is the
// front one: the fill's own sum (ps D409F9B5) with the draw's depth in place of the depth buffer's, 0 behind or on last frame's camera plane
// [NV: Donut gbuffer_ps.hlsl:86, the motion where the surface is drawn; motion_vectors.hlsli:31, clipPos.w <= 0].
cbuffer camera : register(b0) {
  float3 camera_position : packoffset(c0);
  float4 g_projection_y : packoffset(c7);  // y: 1 / the tangent of half the vertical field of view, which the fill has in a buffer of its own
  float4 g_last_clip_x : packoffset(c14);
  float4 g_last_clip_y : packoffset(c15);
  float4 g_last_clip_w : packoffset(c17);
  float4 g_view_to_world_x : packoffset(c18);
  float4 g_view_to_world_y : packoffset(c19);
  float4 g_view_to_world_z : packoffset(c20);
  float4 g_inverse_view_projection_w : packoffset(c33);
  float g_aspect_ratio : packoffset(c36.w);
  float g_vpos_texel_offset : packoffset(c38);
  float4 g_viewport_dimensions : packoffset(c39);
  float2 g_viewport_origin : packoffset(c40);
  float2 g_prev_camera_jitter : packoffset(c65);
}

float2 main(float4 position : SV_Position) : SV_Target0 {
  const float2 pixel = position.xy - g_viewport_origin;
  const float2 clip = (pixel + g_vpos_texel_offset) * g_viewport_dimensions.zw * float2(2.f, -2.f) + float2(-1.f, 1.f);
  const float view_distance = 1.f / dot(float4(clip, position.z, 1.f), g_inverse_view_projection_w);
  const float3 ray = float3(clip * float2(g_aspect_ratio, 1.f) / g_projection_y.y, 1.f);
  const float4 world = float4(camera_position + view_distance * float3(dot(g_view_to_world_x.xyz, ray), dot(g_view_to_world_y.xyz, ray), dot(g_view_to_world_z.xyz, ray)), 1.f);
  const float last_w = dot(world, g_last_clip_w);
  if (last_w <= 0.f) return 0.f;
  const float2 last = float2(dot(world, g_last_clip_x), dot(world, g_last_clip_y)) / last_w;
  // This frame's jitter stays in it, as in the fill's.
  return (pixel * g_viewport_dimensions.zw * float2(2.f, -2.f) + float2(-1.f, 1.f)) - last + g_prev_camera_jitter;
}
