/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Private: 0x52594504's full-screen triangle with the view rays the game's pass has (camera to the far plane), for the
// upscaler's inputs in a frame without that pass.
cbuffer ViewRays : register(b0) {
  float4 unused_batch[6];  // the preparation's PER_BATCH
  float4 Corner;           // at uv 0, 0
  float4 Across;           // to uv 1, 0
  float4 Down;             // to uv 0, 1
}

void main(
    uint id : SV_VertexID,
    out float4 position : SV_Position0,
    out float4 uv : TEXCOORD0,
    out float4 ray : TEXCOORD1) {
  const float2 corner = float2((id << 1) & 2, id & 2);
  position = float4(corner * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.f, 1.f);
  uv = float4(corner, 0.f, 0.f);
  ray = float4(Corner.xyz + (Across.xyz * corner.x) + (Down.xyz * corner.y), 0.f);
}
