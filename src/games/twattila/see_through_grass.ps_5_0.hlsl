/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Blended grass (0x0F7F49E2 and the nineteen others of its family) as the nearest layer: see_through_layer.hlsli.
#include "./see_through_layer.hlsli"

Layer main(float4 position : SV_Position, float4 colour : COLOR0, float4 world : TEXCOORD0, float2 uv : TEXCOORD1, float2 burn : TEXCOORD6, float4 unused_2 : TEXCOORD2,
           float4 unused_3 : TEXCOORD3, float4 unused_4 : TEXCOORD4, float4 unused_5 : TEXCOORD5, float4 now : MOTION0, float4 before : MOTION1)
{
  const float burnt = saturate(burn.y);
  const float alpha = colour_map.Sample(colour_sampler, uv).a;
  const float mixed = saturate(alpha + burnt * (burnt_map.Sample(burnt_sampler, uv).a - alpha));
  const float noise = noise_map.Sample(noise_sampler, uv * 100.f).x;
  const float eaten = (noise + burnt * (1.1f - noise)) * mixed - (0.01f + burnt * burnt);
  // Seen edge-on. The order of the two derivatives is the game's: the other one turns the normal away from the viewer, and no grass is left.
  const float3 normal = normalize(cross(ddx_coarse(world.xyz), ddy_coarse(world.xyz)));
  const float facing = saturate(2.f * dot(normal, normalize(camera_position - world.xyz)));
  const float edge = facing - noise_map.Sample(noise_sampler, uv * 20.f).x;
  if (min(min(eaten, mixed - 0.5f), edge) < 0.f) discard;
  return LayerOf(alpha, now, before);
}
