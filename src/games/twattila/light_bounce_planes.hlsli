/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental), the planes (light_bounce.hpp): each trace texel's depth buffer value and the normal of the
// depth buffer's own surface there, for light_bounce_trace.hlsli's LIGHT_BOUNCE_PLANES (packed as the prepared geometry,
// light_bounce_levels_texel its levels): the G-buffer's normal bends with the normal map, a piece of a plane along it would
// lie beside the surface. Drawn between the prepare and the levels when the screen-space trace follows. Game-neutral: the
// includer's light_bounce.hlsli first (BounceDepth, BounceViewPositionAt, BounceViewportSize).
// NVIDIA's view normals from depth (nvpro-samples vk_animated_clusters, hbao_viewnormal.comp.glsl, after atyuwen 2017): five taps an
// axis, the side whose two pixels go on to this pixel's depth, turned to the camera; both sides in line: the step between their ends.
// [OURS, R-1959: a side counts only within 5% of its step, else the direction is the camera's; NVIDIA always takes the better side.
// Where both find a plane they agree. In deep grass four of five texels have none: there the bounce is 4.1 times the right light, 6.1
// with NVIDIA's, 8.8 without the rejection. The camera sees the side that faces it.]
#include "./light_bounce.h"

// Along one screen axis five taps of the depth buffer's value, which is affine on screen over a plane: a side is in line
// where its second difference is at most 5% of its step (BitmaskPlaneDepth's), a side past the view's edge never. Both sides
// and the pixel between them in line: the step between the outer taps, else the better side's. False: neither.
bool BouncePlaneStep(int2 texel, int2 axis, float depth, float3 position, out float3 axis_step) {
  const int2 last = int2(BounceViewportSize()) - 1;
  const float4 taps = float4(BounceDepth(max(texel - 2 * axis, 0)), BounceDepth(max(texel - axis, 0)),
                             BounceDepth(min(texel + axis, last)), BounceDepth(min(texel + 2 * axis, last)));
  const float minus = abs(depth - 2.f * taps.y + taps.x);
  const float plus = abs(depth - 2.f * taps.z + taps.w);
  const bool minus_in = all(texel - 2 * axis >= 0) && minus <= 0.05f * abs(taps.x - depth);
  const bool plus_in = all(texel + 2 * axis <= last) && plus <= 0.05f * abs(taps.w - depth);
  const bool through = abs(taps.y - 2.f * depth + taps.z) <= 0.05f * abs(taps.z - taps.y);
  const float3 before = BounceViewPositionAt(texel - 2 * axis, taps.x);
  const float3 after = BounceViewPositionAt(texel + 2 * axis, taps.w);
  axis_step = position - before;
  if (minus_in && plus_in && through) {
    axis_step = after - before;
  } else if (plus_in && (!minus_in || plus <= minus)) {
    axis_step = after - position;
  }
  return minus_in || plus_in;
}

void main(float4 v0 : SV_Position0, out uint2 o0 : SV_Target0) {
  const int2 texel = int2(v0.xy) * (int)LB.scale;
  const float depth = BounceDepth(texel);
  const float3 position = BounceViewPositionAt(texel, depth);
  // No plane (an axis with no side in line): facing the camera.
  float3 normal = -normalize(position);
  float3 across;
  float3 down;
  const bool across_in = BouncePlaneStep(texel, int2(1, 0), depth, position, across);
  const bool down_in = BouncePlaneStep(texel, int2(0, 1), depth, position, down);
  const float3 plane = cross(across, down);
  const float facing = dot(plane, normal);
  if (across_in && down_in && facing != 0.f) {
    normal = normalize(plane) * ((facing < 0.f) ? -1.f : 1.f);
  }
  float2 octahedron = normal.xy / (abs(normal.x) + abs(normal.y) + abs(normal.z));
  if (normal.z < 0.f) octahedron = (1.f - abs(octahedron.yx)) * ((octahedron >= 0.f) ? 1.f : -1.f);
  // precise: the same plane to the last bit in every shader that finds it this way.
  precise const uint2 encoded = uint2(round(saturate(octahedron * 0.5f + 0.5f) * 65535.f));
  o0 = uint2(asuint(depth), encoded.x | (encoded.y << 16));
}
