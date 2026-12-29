/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A blended leaf (0x6613EF33 and the nineteen others of its family) as the nearest layer: see_through_layer.hlsli.
#include "./see_through_layer.hlsli"

// The Dawnless Days' leaves drop what is nearer than this; the game's own bind nothing here (0).
cbuffer near_range : register(b13)
{
  float nearest : packoffset(c4);
}

Layer main(float4 position : SV_Position, float4 world : TEXCOORD0, float3 uv_tint : TEXCOORD1, float burn : TEXCOORD5, float4 normal_fade : TEXCOORD2,
           float4 tangent : TEXCOORD3, float3 bitangent : TEXCOORD4, nointerpolation uint selected : POSITION1, float4 now : MOTION0, float4 before : MOTION1)
{
  if (distance(world.xyz, camera_position) < nearest) discard;
  const float alpha = colour_map.SampleBias(colour_sampler, uv_tint.xy, -0.87f).a;
  const float noise = noise_map.Sample(noise_sampler, uv_tint.xy * 10.f).x;
  if (normal_fade.w * saturate(noise + normal_fade.w) > 0.5f) discard;
  return LayerOf(alpha, now, before);
}
