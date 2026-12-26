/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Shogun 2 ray tracing: the campaign map's waving flags as the shadow pass draws them (rigidtextureblendwind vs30_shadow, 40E181C2, the
// shader their G-buffer draws have too: placed by its instance's rows v6-v8, swayed by COLOR0.w and the wind, more by v13.x) for the
// outside-view geometry shader: the game's corner in world space with its sway and the UV of its pixel shader's first texture
// (DBE0C5C4: the product of up to eight textures' alphas; the rays take the first one's, as in view).
#include "./rt_cascade_leaf.hlsli"

cbuffer camera_VS_PS : register(b0)
{
  float time_in_sec : packoffset(c35);
}

cbuffer wind_VS : register(b1)
{
  float2 g_wind_direction : packoffset(c0);
}

cbuffer texture_scale_VS : register(b2)
{
  float4 texture0_offset_scale : packoffset(c0);
  float wind_offset : packoffset(c8);
}

RtCascadeLeaf main(float4 v0 : POSITION0, float2 v1 : TEXCOORD0, float4 v2 : NORMAL0, float4 v3 : NORMAL1, float4 v4 : NORMAL2,
                   float4 v5 : COLOR0, float4 v6 : POSITION1, float4 v7 : POSITION2, float4 v8 : POSITION3, float4 v9 : POSITION4,
                   float4 v10 : POSITION5, float4 v11 : POSITION6, float4 v12 : TEXCOORD1, float v13 : TEXCOORD2)
{
  const float4 local = float4(v0.xyz, 1.f);
  const float3 placed = float3(dot(local, v6), dot(local, v7), dot(local, v8));
  // The game's sway: each flag's own time (its material's wind_offset), two waves along the wind by the placed height, a drift with it
  // and a flutter by the corner's x.
  const float time = (time_in_sec * ((wind_offset * 0.5f) + 0.75f)) + (wind_offset * 20.f);
  const float2 waves = sin((time * float2(10.f, 5.f)) + (placed.y * float2(10.f, 100.f)));
  const float drift = (0.5f * sin((time * 20.f) + placed.y)) + 0.5f;
  const float2 along = g_wind_direction * ((0.1f * waves.x * waves.y) + (0.35f * drift));
  const float flutter = 0.07f * sin((time * 10.f) + v0.x);
  RtCascadeLeaf leaf;
  leaf.position = 0.f;
  leaf.uv = (texture0_offset_scale.zw * v1) + texture0_offset_scale.xy;
  leaf.burn = 0.f;
  leaf.fade = 1.f;
  leaf.world = float4(placed + ((float3(along.x, 0.f, along.y) + flutter) * v5.w * v13), 1.f);
  return leaf;
}
