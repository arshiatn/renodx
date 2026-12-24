/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The motion of fx_rigidtextureblend's banners (vs 0x03298FD5), placed by their instance's rows v6-v8: the same corner now and, by last
// frame's rows (motion_rigid.cs), last frame.
#include "./motion_placed.hlsli"

PlacedMotion main(
  float4 v0 : POSITION0,
  float4 v1 : TEXCOORD0,
  float4 v2 : NORMAL0,
  float4 v3 : NORMAL1,
  float4 v4 : NORMAL2,
  float4 v5 : COLOR0,
  float4 v6 : POSITION1,
  float4 v7 : POSITION2,
  float4 v8 : POSITION3)
{
  float4 rows[3] = {v6, v7, v8};
  float4 previous_rows[3];
  MotionPreviousRigidPlacement(rows, previous_rows);
  return PlacedOutputs(Placed(v0.xyz, rows), Placed(v0.xyz, previous_rows));
}
