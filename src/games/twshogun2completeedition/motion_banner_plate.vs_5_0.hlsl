/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Shogun 2 object motion: banner plates and crests (rigidtextureblend E093C89F) with last frame's rows, which their instances carry (v9-v11,
// as the campaign's flags' do: the game's own velocity input, TEXCOORD8, that no pixel shader of theirs writes). SV_Position as the
// game's, this frame's and last frame's clip positions without the jitter.
cbuffer camera_VS_PS : register(b0)
{
  float4x4 view_projection : packoffset(c10);
}

#include "./motion.hlsli"

void main(
  float4 v0 : POSITION0,
  float2 v1 : TEXCOORD0,
  float4 v2 : NORMAL0,
  float4 v3 : NORMAL1,
  float4 v4 : NORMAL2,
  float4 v5 : COLOR0,
  float4 v6 : POSITION1,
  float4 v7 : POSITION2,
  float4 v8 : POSITION3,
  float4 v9 : POSITION4,
  float4 v10 : POSITION5,
  float4 v11 : POSITION6,
  out float4 motion_position : SV_Position0,
  out float4 motion_clip : TEXCOORD0,
  out float4 motion_previous_clip : TEXCOORD1)
{
  const float4 local = float4(v0.xyz, 1.f);
  const float4 world = float4(dot(local, v6), dot(local, v7), dot(local, v8), 1.f);
  // [OURS] rows never filled (all 0) would put last frame at the world's origin: such a plate stands still.
  const float4 previous_world =
      (any(v9.xyz != 0.f) ? float4(dot(local, v9), dot(local, v10), dot(local, v11), 1.f) : world);
  motion_position = float4(dot(world, view_projection._m00_m10_m20_m30), dot(world, view_projection._m01_m11_m21_m31),
                           dot(world, view_projection._m02_m12_m22_m32), dot(world, view_projection._m03_m13_m23_m33));
  motion_clip = float4(dot(world, motion_current[0]), dot(world, motion_current[1]), dot(world, motion_current[2]),
                       dot(world, motion_current[3]));
  motion_previous_clip = float4(dot(previous_world, motion_previous[0]), dot(previous_world, motion_previous[1]),
                                dot(previous_world, motion_previous[2]), dot(previous_world, motion_previous[3]));
}
