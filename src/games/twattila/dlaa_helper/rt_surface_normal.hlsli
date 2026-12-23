/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The surface's normal from the pixels' places, as every pass of the helper's ray tracing takes it, and Ryse's Torch and Lamp Shadows,
// which must know where the helper sent no ray.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SURFACE_NORMAL_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SURFACE_NORMAL_HLSLI_

#include "../depth_normal.hlsli"

// A pixel's neighbours' positions, one and two pixels away (clamped to the screen): what SurfaceNormal and Planar read. Loaded with the pixel's
// own position, they cost one wait, not one after each test (Nsight at 4K: the paths' and the reflections' starts waited
// for their screen loads two and three times over, 17% and 22% of the passes).
struct Neighbours {
  float4 left;
  float4 right;
  float4 above;
  float4 below;
  float4 left_2;
  float4 right_2;
  float4 above_2;
  float4 below_2;
};

// 1 / view depth of a place seen from `eye` along `forward` (row 3 of its camera's registers); 0: the sky.
float InverseViewDepth(float4 place, float3 eye, float3 forward) {
  return (place.w > 0.f) ? 1.f / dot(place.xyz - eye, forward) : 0.f;
}

// The surface's normal at a pixel of a picture of `size`, facing the camera at `eye` with the registers `rows` (clip = (dot(place, rows[0]), ...)): NVIDIA's
// from depth (../depth_normal.hlsli), as the ambient occlusion and the screen-space Light Bounce have it. By the view depth, not by the
// places' w: 1 / view depth runs straight along a plane, 1 / distance does not. A position without a place (the sky) is no neighbour.
float3 SurfaceNormalBy(int2 pixel, int2 size, float4 position, Neighbours neighbours, float4 rows[4], float3 eye) {
  const int2 last = size - 1;
  const float3 forward = rows[3].xyz;
  const float depth = InverseViewDepth(position, eye, forward);
  const float4 depths_x = float4(InverseViewDepth(neighbours.left_2, eye, forward), InverseViewDepth(neighbours.left, eye, forward),
                                 InverseViewDepth(neighbours.right, eye, forward), InverseViewDepth(neighbours.right_2, eye, forward));
  const float4 depths_y = float4(InverseViewDepth(neighbours.above_2, eye, forward), InverseViewDepth(neighbours.above, eye, forward),
                                 InverseViewDepth(neighbours.below, eye, forward), InverseViewDepth(neighbours.below_2, eye, forward));
  const bool4 there_x = bool4(pixel.x >= 2 && neighbours.left_2.w > 0.f, pixel.x >= 1 && neighbours.left.w > 0.f,
                              pixel.x + 1 <= last.x && neighbours.right.w > 0.f, pixel.x + 2 <= last.x && neighbours.right_2.w > 0.f);
  const bool4 there_y = bool4(pixel.y >= 2 && neighbours.above_2.w > 0.f, pixel.y >= 1 && neighbours.above.w > 0.f,
                              pixel.y + 1 <= last.y && neighbours.below.w > 0.f, pixel.y + 2 <= last.y && neighbours.below_2.w > 0.f);
  // The screen's axes in the world: rows 0 and 1 without the picture's jitter, their part along row 3.
  const float3 screen_x = rows[0].xyz - forward * (dot(rows[0].xyz, forward) / dot(forward, forward));
  const float3 screen_y = rows[1].xyz - forward * (dot(rows[1].xyz, forward) / dot(forward, forward));
  const float3 along_x = NvidiaTangentOf(depths_x, there_x, depth, position.xyz - neighbours.left.xyz, neighbours.right.xyz - position.xyz, screen_x);
  const float3 along_y = NvidiaTangentOf(depths_y, there_y, depth, position.xyz - neighbours.above.xyz, neighbours.below.xyz - position.xyz, screen_y);
  const float3 to_eye = eye - position.xyz;
  float3 normal = cross(along_y, along_x);
  // 0: neighbours whose places round to one, far from the map's origin.
  const float normal_length = length(normal);
  normal = (normal_length > 0.f) ? normal / normal_length : normalize(to_eye);
  return (dot(normal, to_eye) < 0.f) ? -normal : normal;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SURFACE_NORMAL_HLSLI_
