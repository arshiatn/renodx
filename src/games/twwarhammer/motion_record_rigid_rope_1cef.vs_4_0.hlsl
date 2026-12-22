/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The placed ropes' record (motion_rigid_rope_1cef): 0x1CEFE3BB's instance rows for motion_rigid.cs, one point an instance.
#include "./motion.hlsli"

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
  out float4 motion_row0 : TEXCOORD0,
  out float4 motion_row1 : TEXCOORD1,
  out float4 motion_row2 : TEXCOORD2,
  out uint4 motion_record : TEXCOORD3)
{
  motion_row0 = v5;
  motion_row1 = v6;
  motion_row2 = v7;
  motion_record = uint4(motion_unit.x, motion_unit.w, 0u, 0u);
}
