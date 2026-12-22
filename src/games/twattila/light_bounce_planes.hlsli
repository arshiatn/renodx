/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental), the planes (light_bounce.hpp): each trace texel's depth buffer value and the normal of the
// depth buffer's own surface there, for light_bounce_trace.hlsli's LIGHT_BOUNCE_PLANES (packed as the prepared geometry,
// light_bounce_levels_texel its levels): the G-buffer's normal bends with the normal map, a piece of a plane along it would
// lie beside the surface. Drawn between the prepare and the levels when the screen-space trace follows. Game-neutral: the
// includer's light_bounce.hlsli first (BounceDepth, BounceViewPositionAt, BounceViewportSize), and BOUNCE_SKY_DEPTH (light_bounce_trace).
// NVIDIA's view normals from depth, line by line (nvpro-samples vk_animated_clusters, hbao_viewnormal.comp.glsl:39-45, 53-74, 90-93;
// Copyright (c) 2018-2026 NVIDIA CORPORATION, Apache License 2.0; after atyuwen 2017). Changed from it: HLSL; the depth buffer's value in
// place of 1 / view depth (affine in it, so the same side misses less); stored as the prepared geometry, not in 8 bits a channel.
// R-2784: this replaced a rule that took no side missing by over 5% of its step. That one found no plane on far flat ground, where a
// pixel's step is under the depth's rounding: on a battle by day it let 0.36 of the light through, this 0.51, right is 0.56.
#include "./light_bounce.h"

// The tangent along one screen axis: the side whose two pixels go on to this pixel's depth; no side with two surface pixels: whichever
// neighbour exists; none: the screen axis.
float3 NvidiaTangent(int2 texel, int2 axis, float depth, float3 position) {
  const int2 last = int2(BounceViewportSize()) - 1;
  const float4 taps = float4(BounceDepth(max(texel - 2 * axis, 0)), BounceDepth(max(texel - axis, 0)),
                             BounceDepth(min(texel + axis, last)), BounceDepth(min(texel + 2 * axis, last)));
  const bool minus_1 = all(texel - axis >= 0) && taps.y != BOUNCE_SKY_DEPTH;
  const bool minus_2 = all(texel - 2 * axis >= 0) && taps.x != BOUNCE_SKY_DEPTH;
  const bool plus_1 = all(texel + axis <= last) && taps.z != BOUNCE_SKY_DEPTH;
  const bool plus_2 = all(texel + 2 * axis <= last) && taps.w != BOUNCE_SKY_DEPTH;
  const float minus = (minus_1 && minus_2) ? abs(2.f * taps.y - taps.x - depth) : 1.0e30f;
  const float plus = (plus_1 && plus_2) ? abs(2.f * taps.z - taps.w - depth) : 1.0e30f;
  const float3 before = position - BounceViewPositionAt(texel - axis, taps.y);
  const float3 after = BounceViewPositionAt(texel + axis, taps.z) - position;
  if (plus >= 1.0e30f && minus >= 1.0e30f) return plus_1 ? after : (minus_1 ? before : float3(axis, 0.f));
  return (plus <= minus) ? after : before;
}

float3 NvidiaPlaneNormal(int2 texel, float depth, float3 position) {
  const float3 normal = normalize(cross(NvidiaTangent(texel, int2(1, 0), depth, position), NvidiaTangent(texel, int2(0, 1), depth, position)));
  return (dot(normal, position) > 0.f) ? -normal : normal;
}

void main(float4 v0 : SV_Position0, out uint2 o0 : SV_Target0) {
  const int2 texel = int2(v0.xy) * (int)LB.scale;
  const float depth = BounceDepth(texel);
  const float3 normal = NvidiaPlaneNormal(texel, depth, BounceViewPositionAt(texel, depth));
  float2 octahedron = normal.xy / (abs(normal.x) + abs(normal.y) + abs(normal.z));
  if (normal.z < 0.f) octahedron = (1.f - abs(octahedron.yx)) * ((octahedron >= 0.f) ? 1.f : -1.f);
  // precise: the same plane to the last bit in every shader that finds it this way.
  precise const uint2 encoded = uint2(round(saturate(octahedron * 0.5f + 0.5f) * 65535.f));
  o0 = uint2(asuint(depth), encoded.x | (encoded.y << 16));
}
