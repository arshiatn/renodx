/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Water Caustics, step 2 b: the listed footprints in their depth slices, six vertices without a buffer each. The quad
// spans the landed place's change to the neighbouring points [NV: Ray Tracing Gems II 30.3.1, 30.2.2], each half axis at least a texel
// [REF: Heckbert 1989, the elliptical average's smallest filter]: a line of light thinner than a texel keeps its light.
#include "./water_light_quad.hlsli"

ByteAddressBuffer footprints : register(t1);  // water_light_list.cs

struct Footprint {
  float4 position : SV_Position;
  float2 place : TEXCOORD0;  // -1 to 1 along its two differences
  nointerpolation float light : TEXCOORD1;
#ifndef WATER_LIGHT_ONE_SLICE
  uint slice : SV_RenderTargetArrayIndex;
#endif
};

Footprint main(uint vertex : SV_VertexID) {
  static const float2 CORNERS[6] = {{-1.f, -1.f}, {1.f, -1.f}, {-1.f, 1.f}, {-1.f, 1.f}, {1.f, -1.f}, {1.f, 1.f}};
  const uint item = footprints.Load(4u * (vertex / 6u));
  const int2 at = int2(item & 511u, (item >> 9u) & 511u);
  const uint slice = item >> 18u;
  const float4 bend = bend_map.Load(int4(at, light_level, 0));
  const Quad quad = QuadOf(at, bend.xy, LandedChange(at), slice);
  const float2 corner = CORNERS[vertex % 6u];
  const float2 landed = quad.middle + quad.across * corner.x + quad.along * corner.y;
  Footprint output;
  output.position = float4(landed / float(WATER_LIGHT_TEXELS) * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.5f, 1.f);
  output.place = corner;
  output.light = ((bend.w > 0.f) ? (bend.z / LightBrought(bend_map)) : 1.f) * WATER_LIGHT_TEXELS_A_POINT * WATER_LIGHT_TEXELS_A_POINT / quad.area;
#ifdef WATER_LIGHT_ONE_SLICE
  if (slice != light_slice) output.position = float4(0.f, 0.f, 2.f, 1.f);  // another slice's: clipped
#else
  output.slice = slice;
#endif
  return output;
}
