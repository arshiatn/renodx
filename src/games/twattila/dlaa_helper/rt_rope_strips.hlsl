/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Ropes for the rays (dlaa_bridge.h RT_ROPE). The game draws a rope as one flat ribbon that it turns to its camera, and lights it as a round
// one: a ray from the side met a thin line or nothing, and a rope's shadow changed as the camera turned. Here the ribbon's pairs of corners
// become the rope's own line, and the line the strips that NVIDIA traces a thin round thing by, made anew each frame
// [NV: RTXCR samples/pathtracer/shaders/morphTargetAnimation.cs.hlsl:153-208, a compute pass before the build; rt_crossed_strips.hlsli].
// Before the scene data, which then takes the strips as any capture that moves. A thread a piece of rope = two triangles of the ribbon.
//
// `points`: the line, float4 (place, the bare half width), a rope with n triangles has n / 2 + 1 behind each other: piece p lies between the
// points p + p / (n / 2) and the next one. Strips and round lines both are made from it. What the game cut off or never wrote is NaN.
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_rope_strips.h -Vn RT_ROPE_STRIPS.
#define SCENE_GROUP 64
#include "./rt_scene_data.hlsli"
#include "./rt_crossed_strips.hlsli"

cbuffer Dispatch : register(b1) {
  uint source;          // the ribbon's first corner, in any piece
  uint pieces;
  uint thing_pieces;    // of one rope
  uint strips;          // the first corner of HAIR_PIECE_CORNERS a piece, in the helper's own piece
  uint points;          // the first point there
};

static const float LEAST_RADIUS = 0.001f;  // metres; the game's ropes have .031

// The middle and the half width of the ribbon where the corners `one` and `other` lie across it.
float4 RopePoint(uint one, uint other) {
  const float3 a = asfloat(BuildCorner(one).xyz);
  const float3 b = asfloat(BuildCorner(other).xyz);
  const float radius = 0.5f * distance(a, b);
  if (GarbageCorner(a) || GarbageCorner(b) || radius < LEAST_RADIUS) return asfloat(0x7FC00000u);
  return float4(0.5f * (a + b), radius);
}

[numthreads(SCENE_GROUP, 1, 1)]
void main(uint piece : SV_DispatchThreadID) {
  if (piece >= pieces) return;
  // The ribbon is a strip of triangles j, j + 1, j + 2, written out as a list: a piece's two are its corners' numbers 0, 1, 2 and 1, 2, 3.
  const uint first = source + (piece * 6u);
  const float4 start = RopePoint(first, first + 1u);
  const float4 end = RopePoint(first + 4u, first + 5u);
  const uint thing = piece / thing_pieces;
  vertices_written.Store4((points + piece + thing) * 16u, asuint(start));
  if (piece % thing_pieces == thing_pieces - 1u) {
    vertices_written.Store4((points + piece + thing + 1u) * 16u, asuint(end));
  }
  const bool stands = !NotFinite(start.xyz) && !NotFinite(end.xyz) && distance(start.xyz, end.xyz) > 1e-6f;
  float3 corners[HAIR_PIECE_CORNERS];
  CrossedStrips(start, end, corners);
  [unroll]
  for (uint corner = 0u; corner < HAIR_PIECE_CORNERS; ++corner) {
    vertices_written.Store4((strips + (piece * HAIR_PIECE_CORNERS) + corner) * 16u, uint4(stands ? asuint(corners[corner]) : INACTIVE, 0u));
  }
}
