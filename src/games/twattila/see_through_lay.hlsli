/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// See-through things with rays of their own (see_through.hpp): what the rays say at a pixel of the game's own pass that lays its blended leaves and
// grass over the scene, and the way the game packs their light.

Texture2D<float4> see_through_answer : register(t2);  // rgb the layers' light, a what they let through; a below 0: no answer
Texture2D<float2> see_through_layer : register(t3);   // the nearest layer's alpha; above 0 in y: a draw here is not in the rays

cbuffer camera_VS_PS : register(b0)
{
  float4 g_screen_size : packoffset(c27);
}

// The pass's colour where the rays answered. [NV: Godot path tracing raytracing_closest_hit_common_inc.glsl:848-881, the mix of all layers is laid whole;
// the game's blend state then does light + (1 - covered) x scene.]
bool RaysAnswer(uint2 pixel, out float4 laid)
{
  const float4 answer = see_through_answer.Load(int3(pixel, 0));
  const float2 layer = see_through_layer.Load(int3(pixel, 0));
  laid = float4(answer.rgb, 1.f - answer.a);
  return answer.a >= 0.f && layer.x > 0.f && layer.y == 0.f;
}

// Six bits of whole light and four or five of its fraction a channel, already weighted by the alpha.
float3 GameLight(uint packed_light)
{
  const float3 whole = float3(packed_light & 63u, (packed_light >> 6) & 63u, (packed_light >> 12) & 63u);
  const float3 fraction = float3((packed_light >> 18) & 15u, (packed_light >> 22) & 31u, packed_light >> 27);
  return fraction * float3(1.f / 15.f, 1.f / 31.f, 1.f / 31.f) + whole;
}
