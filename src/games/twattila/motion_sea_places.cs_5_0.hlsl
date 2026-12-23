/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Where this frame's draw puts each vertex of the battle sea, by the game's own function (motion_draw_ocean.vs's GameMain with its
// constants, sea bed and clock), and its resting place: two texels a vertex, kept for the next frame (motion_sea_pixels.cs).
#define main OceanDrawMain
#include "./motion_draw_ocean.vs_4_0.hlsl"
#undef main

Buffer<float> sea_vertices : register(t1);    // the game's: the moved place, the resting place, the waves' share
RWBuffer<float4> sea_places : register(u0);

[numthreads(64, 1, 1)]
void main(uint vertex : SV_DispatchThreadID)
{
  uint floats;
  sea_vertices.GetDimensions(floats);
  if (vertex >= floats / 7u) return;
  float v[7];
  [unroll]
  for (uint at = 0u; at < 7u; ++at) v[at] = sea_vertices[vertex * 7u + at];
  // Identity rows: the world position comes out as the clip position.
  motion_rows[0] = float4(1.f, 0.f, 0.f, 0.f);
  motion_rows[1] = float4(0.f, 1.f, 0.f, 0.f);
  motion_rows[2] = float4(0.f, 0.f, 1.f, 0.f);
  motion_rows[3] = float4(0.f, 0.f, 0.f, 1.f);
  motion_time = time_in_sec;
  float4 o0 = 0.f;
  float4 o1 = 0.f;
  float4 o2 = 0.f;
  float4 o3 = 0.f;
  float4 o4 = 0.f;
  float4 o5 = 0.f;
  float4 o6 = 0.f;
  float4 o7 = 0.f;
  GameMain(float4(v[0], v[1], v[2], 1.f), float4(v[3], v[4], v[5], 1.f), v[6], o0, o1, o2, o3, o4, o5, o6, o7);
  sea_places[vertex * 2u] = o0;
  sea_places[vertex * 2u + 1u] = float4(v[3], v[5], 0.f, 0.f);
}
