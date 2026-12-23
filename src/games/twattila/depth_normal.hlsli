/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_DEPTH_NORMAL_HLSLI_
#define SRC_GAMES_TWATTILA_DEPTH_NORMAL_HLSLI_

// NVIDIA's view normals from depth, line by line (nvpro-samples vk_animated_clusters, hbao_viewnormal.comp.glsl:39-45, 53-74, 90-93;
// Copyright (c) 2018-2026 NVIDIA CORPORATION, Apache License 2.0; after atyuwen 2017). Changed from it: HLSL; the depth buffer's value in
// place of 1 / view depth (affine in it, so the same side misses less); the miss 2 x near - far - this one summed so that a 24-bit depth
// rounds nothing (of two sides that miss alike the rounding took the other one). Its neighbours are full-size pixels, whatever the pass's
// own size.
//
// The includer defines, for a full-size pixel `texel` (int2) of the view, which starts at texel 0:
//   DEPTH_NORMAL_DEPTH(texel)            the depth buffer's value
//   DEPTH_NORMAL_POSITION(texel, depth)  the view-space position there (the camera at 0)
//   DEPTH_NORMAL_SIZE                    the view's pixels (int2)
//   DEPTH_NORMAL_SKY                     the depth buffer's value where nothing is drawn

// The tangent along one screen axis: the side whose two pixels go on to this pixel's depth; no side with two surface pixels: whichever
// neighbour exists; none: the screen axis.
float3 NvidiaTangent(int2 texel, int2 axis, float depth, float3 position) {
  const int2 last = DEPTH_NORMAL_SIZE - 1;
  const float4 taps = float4(DEPTH_NORMAL_DEPTH(max(texel - 2 * axis, 0)), DEPTH_NORMAL_DEPTH(max(texel - axis, 0)),
                             DEPTH_NORMAL_DEPTH(min(texel + axis, last)), DEPTH_NORMAL_DEPTH(min(texel + 2 * axis, last)));
  const bool minus_1 = all(texel - axis >= 0) && taps.y != DEPTH_NORMAL_SKY;
  const bool minus_2 = all(texel - 2 * axis >= 0) && taps.x != DEPTH_NORMAL_SKY;
  const bool plus_1 = all(texel + axis <= last) && taps.z != DEPTH_NORMAL_SKY;
  const bool plus_2 = all(texel + 2 * axis <= last) && taps.w != DEPTH_NORMAL_SKY;
  const float minus = (minus_1 && minus_2) ? abs((taps.y - taps.x) + (taps.y - depth)) : 1.0e30f;
  const float plus = (plus_1 && plus_2) ? abs((taps.z - taps.w) + (taps.z - depth)) : 1.0e30f;
  const float3 before = position - DEPTH_NORMAL_POSITION(texel - axis, taps.y);
  const float3 after = DEPTH_NORMAL_POSITION(texel + axis, taps.z) - position;
  if (plus >= 1.0e30f && minus >= 1.0e30f) return plus_1 ? after : (minus_1 ? before : float3(axis, 0.f));
  return (plus <= minus) ? after : before;
}

float3 NvidiaPlaneNormal(int2 texel, float depth, float3 position) {
  const float3 normal = normalize(cross(NvidiaTangent(texel, int2(1, 0), depth, position), NvidiaTangent(texel, int2(0, 1), depth, position)));
  return (dot(normal, position) > 0.f) ? -normal : normal;
}

#endif  // SRC_GAMES_TWATTILA_DEPTH_NORMAL_HLSLI_
