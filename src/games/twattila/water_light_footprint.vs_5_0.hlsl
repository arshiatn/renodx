/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Water Caustics, step 2 b: each point's footprint in every depth slice, six vertices without a buffer, an instance a slice. The quad
// spans the landed place's change to the neighbouring points [NV: Ray Tracing Gems II 30.3.1, 30.2.2], each half axis at least a texel
// [REF: Heckbert 1989, the elliptical average's smallest filter]: a line of light thinner than a texel keeps its light.
#include "./water_light.hlsli"

Texture2DArray<float4> bend_map : register(t0);  // a slice a level, with mips

struct Footprint {
  float4 position : SV_Position;
  float2 place : TEXCOORD0;  // -1 to 1 along its two differences
  nointerpolation float light : TEXCOORD1;
#ifndef WATER_LIGHT_ONE_SLICE
  uint slice : SV_RenderTargetArrayIndex;
#endif
};

Footprint main(uint vertex : SV_VertexID, uint instance : SV_InstanceID) {
  static const float2 CORNERS[6] = {{-1.f, -1.f}, {1.f, -1.f}, {-1.f, 1.f}, {-1.f, 1.f}, {1.f, -1.f}, {1.f, 1.f}};
  static const float TEXELS_A_POINT = float(WATER_LIGHT_TEXELS) / float(WATER_LIGHT_POINTS);
#ifdef WATER_LIGHT_ONE_SLICE
  const uint slice = light_slice;
#else
  const uint slice = instance;
#endif
  const int2 at = int2((vertex / 6u) % WATER_LIGHT_POINTS, (vertex / 6u) / WATER_LIGHT_POINTS);
  const float4 bend = bend_map.Load(int4(at, light_level, 0));
  const int2 low = max(at - 1, 0);
  const int2 high = min(at + 1, int(WATER_LIGHT_POINTS) - 1);
  const float2 along_x = (bend_map.Load(int4(high.x, at.y, light_level, 0)).xy - bend_map.Load(int4(low.x, at.y, light_level, 0)).xy) / float(high.x - low.x);
  const float2 along_z = (bend_map.Load(int4(at.x, high.y, light_level, 0)).xy - bend_map.Load(int4(at.x, low.y, light_level, 0)).xy) / float(high.y - low.y);
  // The slice's depth in its texels.
  const float depth = WaterDepthOf(slice) * float(WATER_LIGHT_TEXELS) / levels[light_level].z;
  // The landed place's change to the next point in x (first column) and in z, in texels, as a turn and a mirrored turn: their lengths'
  // sum and difference are its half axes.
  const float2x2 change = float2x2(TEXELS_A_POINT + depth * along_x.x, depth * along_z.x, depth * along_x.y, TEXELS_A_POINT + depth * along_z.y);
  float2 turn = 0.5f * float2(change._11 + change._22, change._21 - change._12);
  float2 mirror = 0.5f * float2(change._11 - change._22, change._21 + change._12);
  const float turned = length(turn);
  const float mirrored = length(mirror);
  const float wide = max(turned + mirrored, 1.f);
  const float thin = max(abs(turned - mirrored), 1.f) * ((turned < mirrored) ? -1.f : 1.f);
  turn = ((turned > 1e-6f) ? (turn / turned) : float2(1.f, 0.f)) * 0.5f * (wide + thin);
  mirror = ((mirrored > 1e-6f) ? (mirror / mirrored) : float2(1.f, 0.f)) * 0.5f * (wide - thin);
  const float2 corner = CORNERS[vertex % 6u];
  const float2 landed = (float2(at) + 0.5f) * TEXELS_A_POINT + depth * bend.xy
                        + float2((turn.x + mirror.x) * corner.x + (mirror.y - turn.y) * corner.y,
                                 (turn.y + mirror.y) * corner.x + (turn.x - mirror.x) * corner.y);
  Footprint output;
  output.position = float4(landed / float(WATER_LIGHT_TEXELS) * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.5f, 1.f);
  output.place = corner;
  output.light = ((bend.w > 0.f) ? (bend.z / LightBrought(bend_map)) : 1.f) * TEXELS_A_POINT * TEXELS_A_POINT / (wide * abs(thin));
#ifndef WATER_LIGHT_ONE_SLICE
  output.slice = slice;
#endif
  return output;
}
