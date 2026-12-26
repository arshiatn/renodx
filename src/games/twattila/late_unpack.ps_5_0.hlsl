/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The solid things' surface for the helper's late request (late_light.hpp), out of what their dark draws wrote (surface_export.hpp): the
// depth, and the triangle's normal their rays start by, where that draw's depth is the final one. The game's own normal where the
// triangle's is none: a far soldier's card is turned to the camera, not to the light.
#include "./forward_surface.hlsli"

Texture2D<uint4> drawn_material : register(t47);
Texture2D<uint2> drawn_depth : register(t48);
Texture2D<float> scene_depth : register(t49);  // the game's depth now

void main(float4 position : SV_Position, out float depth : SV_Target0, out float4 surface : SV_Target1)
{
  const int3 pixel = int3(position.xy, 0);
  const ForwardSurface drawn = UnpackForwardSurface(drawn_material.Load(pixel), drawn_depth.Load(pixel));
  depth = drawn.depth;
  // 2 steps of the 24-bit depth, as late_combine.ps_5_0.hlsl.
  const bool last = drawn.depth != 0.f && abs(scene_depth.Load(pixel) - drawn.depth) <= 2.f / 16777216.f;
  surface = last ? float4(any(drawn.triangle_normal != 0.f) ? drawn.triangle_normal : drawn.normal, 1.f) : 0.f;
}
