/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The motion shaders of things placed by their instance's rows alone (placed_motion.hpp): what the game's vertex shaders read of its
// constants, and their outputs. Each names every input of the game's in its order: the game's input layout fills them by register.
#ifndef SRC_GAMES_TWWARHAMMER3_MOTION_PLACED_HLSLI_
#define SRC_GAMES_TWWARHAMMER3_MOTION_PLACED_HLSLI_

#include "./motion.hlsli"

cbuffer camera : register(b0)
{
  float4 view_projection[4] : packoffset(c10);  // rows acting on column vectors
  float time_in_sec : packoffset(c35);
}

cbuffer rigid_config_PS : register(b1)
{
  uint g_material_offset : packoffset(c5.y);
}

float3 Placed(float3 corner, float4 rows[3])
{
  return float3(dot(float4(corner, 1.f), rows[0]), dot(float4(corner, 1.f), rows[1]), dot(float4(corner, 1.f), rows[2]));
}

float3 Turned(float3 direction, float4 rows[3])
{
  return float3(dot(direction, rows[0].xyz), dot(direction, rows[1].xyz), dot(direction, rows[2].xyz));
}

float4 Seen(float3 world, float4 camera_rows[4])
{
  return float4(dot(float4(world, 1.f), camera_rows[0]), dot(float4(world, 1.f), camera_rows[1]), dot(float4(world, 1.f), camera_rows[2]),
                dot(float4(world, 1.f), camera_rows[3]));
}

struct PlacedMotion
{
  float4 position : SV_Position;
  float4 clip : TEXCOORD0;
  float4 previous_clip : TEXCOORD1;
};

PlacedMotion PlacedOutputs(float3 world, float3 previous_world)
{
  PlacedMotion output;
  output.position = Seen(world, view_projection);
  output.clip = Seen(world, motion_current);
  output.previous_clip = Seen(previous_world, motion_previous);
  return output;
}

#endif  // SRC_GAMES_TWWARHAMMER3_MOTION_PLACED_HLSLI_
