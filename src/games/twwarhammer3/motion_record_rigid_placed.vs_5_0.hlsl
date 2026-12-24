/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The record of vs 0x03298FD5's and 0x444F1190's instances for motion_rigid.cs, one point per instance through stream output: their rows.
#include "./motion.hlsli"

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
  out float4 motion_row0 : TEXCOORD0,
  out float4 motion_row1 : TEXCOORD1,
  out float4 motion_row2 : TEXCOORD2,
  out uint4 motion_record : TEXCOORD3)
{
  motion_row0 = v6;
  motion_row1 = v7;
  motion_row2 = v8;
  motion_record = uint4(motion_unit.x, motion_unit.w, 0u, 0u);  // no clock of their own
}
