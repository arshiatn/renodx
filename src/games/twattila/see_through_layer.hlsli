/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The nearest of the blended leaves and grass (see_through.hpp): a draw of theirs once more into a depth of its own, with the holes of the game's own
// pixel shader. Its motion in render pixels to where it was last frame, and its picture's alpha, never burnt.

// At places of our own, put there from the game's (see_through.hpp ROWS): the game's shaders have the samplers at different ones.
SamplerState colour_sampler : register(s0);
SamplerState burnt_sampler : register(s1);
SamplerState noise_sampler : register(s2);
Texture2D<float4> colour_map : register(t0);
Texture2D<float4> burnt_map : register(t1);
Texture2D<float4> noise_map : register(t3);

cbuffer camera_VS_PS : register(b0)
{
  float3 camera_position : packoffset(c0);
}

struct Layer
{
  float2 motion : SV_Target0;
  float2 alpha : SV_Target1;  // y: written alone, by a draw that the rays don't have
};

// `now` and `before`: the motion vertex shader's MOTION0 and MOTION1, as dxbc.hpp AddMotionTargets reads them.
Layer LayerOf(float alpha, float4 now, float4 before)
{
  // The game puts a pixel whose alpha rounds to 0 into no list.
  if (floor(saturate(alpha) * 255.f + 0.5f) == 0.f) discard;
  Layer layer;
  layer.motion = (before.w > 0.f ? before.xy / before.w - now.xy / now.w : 0.f);
  layer.alpha = float2(saturate(alpha), 1.f);
  return layer;
}
