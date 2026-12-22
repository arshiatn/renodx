/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Shogun 2's object motion (object_velocity.hpp): burning ships and buildings (rigidburning vs30_main, 0xE872F033), placed by their
// instance's rows v6-v8 as motion_rigid_standard's, but with the vertex buffer's own w (that one takes 1): the same corner this frame
// and, by last frame's rows (motion_rigid.cs), last frame.
#include "./motion.hlsli"

cbuffer camera_VS_PS : register(b0)
{
  float4 view_projection[4] : packoffset(c10);  // rows acting on column vectors
}

// The game's inputs in its order: its input layout fills them by register.
void main(
  float4 v0 : POSITION0,
  float4 v1 : TEXCOORD0,
  float4 v2 : NORMAL0,
  float4 v3 : NORMAL1,
  float4 v4 : NORMAL2,
  float4 v5 : COLOR0,
  float4 v6 : POSITION1,
  float4 v7 : POSITION2,
  float4 v8 : POSITION3,
  out float4 motion_position : SV_Position0,
  out float4 motion_clip : TEXCOORD0,
  out float4 motion_previous_clip : TEXCOORD1)
{
  float4 rows[3] = {v6, v7, v8};
  float4 previous_rows[3];
  MotionPreviousRigidPlacement(rows, previous_rows);
  const float4 world = float4(dot(v6, v0), dot(v7, v0), dot(v8, v0), v0.w);
  const float4 previous_world = float4(dot(previous_rows[0], v0), dot(previous_rows[1], v0), dot(previous_rows[2], v0), v0.w);
  motion_position = float4(dot(world, view_projection[0]), dot(world, view_projection[1]), dot(world, view_projection[2]),
                           dot(world, view_projection[3]));
  motion_clip = float4(dot(world, motion_current[0]), dot(world, motion_current[1]), dot(world, motion_current[2]),
                       dot(world, motion_current[3]));
  motion_previous_clip = float4(dot(previous_world, motion_previous[0]), dot(previous_world, motion_previous[1]),
                                dot(previous_world, motion_previous[2]), dot(previous_world, motion_previous[3]));
}
