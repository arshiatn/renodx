/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Warhammer's placed ropes (rope vs40_main_rigid 0x1CEFE3BB) with last frame's placement: rt_capture_rope_rigid's ribbon (the
// rows' centre line, as wide across the rope as the camera sees it), at this frame's rows and camera and at last frame's rows
// (motion.hlsli, motion_rigid.cs) and camera. Last frame's view axes: its unjittered view-projection's x and y rows.
#include "./motion.hlsli"

cbuffer camera : register(b0) {
  float4 view_rows[4] : packoffset(c1);  // rows acting on column vectors
  float4 projection_rows[4] : packoffset(c5);
}

float3 Ribbon(float3 vertex, float3 normal, float width, float4 rows[3], float3 view_x, float3 view_y) {
  const float scale = length(float3(rows[0].x, rows[1].x, rows[2].x));
  const float3 direction = normalize(normal);
  const float3 along = normalize(float3(dot(direction, rows[0].xyz), dot(direction, rows[1].xyz), dot(direction, rows[2].xyz)));
  const float2 on_screen = normalize(float2(dot(along, view_x), dot(along, view_y)));
  const float2 across = float2(on_screen.y, -on_screen.x) * width * scale;
  return float3(dot(float4(vertex, 1.f), rows[0]), dot(float4(vertex, 1.f), rows[1]), dot(float4(vertex, 1.f), rows[2]))
         + (across.x * view_x) + (across.y * view_y);
}

void main(
  float3 v0 : POSITION0,
  float3 v1 : NORMAL0,
  float2 v2 : TEXCOORD0,
  float2 v3 : TEXCOORD1,
  float2 v4 : TEXCOORD2,
  float4 v5 : POSITION1,
  float4 v6 : POSITION2,
  float4 v7 : POSITION3,
  float4 v8 : POSITION4,
  float4 v9 : POSITION5,
  float4 v10 : POSITION6,
  out float4 motion_position : SV_Position0,
  out float4 motion_clip : TEXCOORD0,
  out float4 motion_previous_clip : TEXCOORD1)
{
  float4 rows[3] = {v5, v6, v7};
  float4 previous_rows[3];
  MotionPreviousRigidPlacement(rows, previous_rows);
  const float4 world = float4(Ribbon(v0, v1, v3.x, rows, view_rows[0].xyz, view_rows[1].xyz), 1.f);
  const float4 previous_world =
      float4(Ribbon(v0, v1, v3.x, previous_rows, normalize(motion_previous[0].xyz), normalize(motion_previous[1].xyz)), 1.f);
  const float4 in_view = float4(dot(world, view_rows[0]), dot(world, view_rows[1]), dot(world, view_rows[2]), dot(world, view_rows[3]));
  motion_position = float4(dot(in_view, projection_rows[0]), dot(in_view, projection_rows[1]), dot(in_view, projection_rows[2]),
                           dot(in_view, projection_rows[3]));
  motion_clip = float4(dot(world, motion_current[0]), dot(world, motion_current[1]), dot(world, motion_current[2]), dot(world, motion_current[3]));
  motion_previous_clip = float4(dot(previous_world, motion_previous[0]), dot(previous_world, motion_previous[1]),
                                dot(previous_world, motion_previous[2]), dot(previous_world, motion_previous[3]));
}
