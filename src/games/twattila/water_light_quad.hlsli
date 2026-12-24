/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Water Caustics: a point's footprint in a depth slice, for the list of those that are read and for their draw: one and the same quad.
#ifndef SRC_GAMES_TWATTILA_WATER_LIGHT_QUAD_HLSLI_
#define SRC_GAMES_TWATTILA_WATER_LIGHT_QUAD_HLSLI_

#include "./water_light.hlsli"

static const float WATER_LIGHT_TEXELS_A_POINT = float(WATER_LIGHT_TEXELS) / float(WATER_LIGHT_POINTS);

Texture2DArray<float4> bend_map : register(t0);  // a slice a level, with mips

struct Quad {
  float2 middle;  // in the slice's texels
  float2 across;  // its half axes, corner to corner: middle +- across +- along
  float2 along;
  float area;     // a quarter of its area
};

// xy, zw: the change of the landed place a metre of depth, to the next point in x and in z. [OURS OP-178: half of that between the points on
// both sides. NVIDIA's (30.13) takes this point and one neighbour along each axis: against light carried down point by point that matches
// 0.89 / 0.89 / 0.91 at 1.5 m sun 60, 1.5 m sun 23.4, 4 m sun 60; both sides 0.94 / 0.93 / 0.94, for the footprint lies around its own point.
// Her size factor set by the user (30.3.1) is 1: a footprint reaches its neighbours' middles, so still water is even.]
float4 LandedChange(int2 at) {
  const int2 low = max(at - 1, 0);
  const int2 high = min(at + 1, int(WATER_LIGHT_POINTS) - 1);
  return float4((bend_map.Load(int4(high.x, at.y, light_level, 0)).xy - bend_map.Load(int4(low.x, at.y, light_level, 0)).xy) / float(high.x - low.x),
                (bend_map.Load(int4(at.x, high.y, light_level, 0)).xy - bend_map.Load(int4(at.x, low.y, light_level, 0)).xy) / float(high.y - low.y));
}

Quad QuadOf(int2 at, float2 bend, float4 landed_change, uint slice) {
  // The slice's depth in its texels.
  const float depth = WaterDepthOf(slice) * float(WATER_LIGHT_TEXELS) / levels[light_level].z;
  // The landed place's change to the next point in x (first column) and in z, in texels, as a turn and a mirrored turn: their lengths'
  // sum and difference are its half axes.
  const float2x2 change = float2x2(WATER_LIGHT_TEXELS_A_POINT + depth * landed_change.x, depth * landed_change.z, depth * landed_change.y,
                                   WATER_LIGHT_TEXELS_A_POINT + depth * landed_change.w);
  float2 turn = 0.5f * float2(change._11 + change._22, change._21 - change._12);
  float2 mirror = 0.5f * float2(change._11 - change._22, change._21 + change._12);
  const float turned = length(turn);
  const float mirrored = length(mirror);
  const float wide = max(turned + mirrored, 1.f);
  const float thin = max(abs(turned - mirrored), 1.f) * ((turned < mirrored) ? -1.f : 1.f);
  turn = ((turned > 1e-6f) ? (turn / turned) : float2(1.f, 0.f)) * 0.5f * (wide + thin);
  mirror = ((mirrored > 1e-6f) ? (mirror / mirrored) : float2(1.f, 0.f)) * 0.5f * (wide - thin);
  Quad quad;
  quad.middle = (float2(at) + 0.5f) * WATER_LIGHT_TEXELS_A_POINT + depth * bend;
  quad.across = float2(turn.x + mirror.x, turn.y + mirror.y);
  quad.along = float2(mirror.y - turn.y, turn.x - mirror.x);
  quad.area = wide * abs(thin);
  return quad;
}

#endif  // SRC_GAMES_TWATTILA_WATER_LIGHT_QUAD_HLSLI_
