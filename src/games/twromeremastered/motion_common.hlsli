/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The motion of what moves on its own (unit_motion.hpp): the constants of its draws, last frame's soldiers and the steps
// every one shares. The motion is NVIDIA's: last frame's place under last frame's camera less this frame's under this
// frame's, both without the jitter [NV: DLSS Programming Guide 310.9.16 3.6; Donut motion_vectors.hlsli:28-39].
#ifndef SRC_GAMES_TWROMEREMASTERED_MOTION_COMMON_HLSLI_
#define SRC_GAMES_TWROMEREMASTERED_MOTION_COMMON_HLSLI_

cbuffer ObjectMotion : register(b9)
{
  float4 g_now[4];   // the main camera's view-projection rows, without the jitter
  float4 g_last[4];  // last frame's
  float2 g_render_size;
  uint g_mesh;       // soldiers: the draw's mesh (1 or more)
  uint g_has_last;   // last frame's tables and camera are really last frame's
  uint g_first_row;  // soldiers: this draw's tables start here in t25; banners: its first banner in t23
  uint3 g_unused;
};

// A drawn soldier of last frame: its row and first bone in last frame's tables, its mesh, and the next one of its chain
// (1 + index; 0: the end) with TWIN.
struct SoldierEntry {
  uint row;
  uint bone;
  uint mesh;
  uint next;
};
static const uint SOLDIER_HEADS = 65536u;
// Twice in last frame with one mesh and different rows: nobody can tell which one it was.
static const uint SOLDIER_TWIN = 0x80000000u;
// [NV: RTX Remix smooth_normals.h:51-53, the longest search of its table by exact bits]
static const uint SOLDIER_STEPS = 128u;

// The four random numbers the game gives a soldier when it is made, in its look record every frame. [OURS OP-375: which
// bytes name a soldier; the rule, last frame's row by an identity and none = no past, is NVIDIA's (RTXPT
// LightsBaker.cpp:533-546, RTXDI PrepareLightsPass.cpp:372-397)]
struct LookRecord {
  uint2 part;
  uint2 scale;
  uint4 colour;
  uint2 mixed;
  uint2 dirt;
};
uint4 SoldierNumbers(StructuredBuffer<LookRecord> records, uint row)
{
  const LookRecord record = records[row];
  return uint4(record.scale, record.dirt);
}

uint SoldierHead(uint4 numbers)
{
  const uint mixed = ((numbers.x * 73856093u) ^ (numbers.y * 19349663u)) ^ ((numbers.z * 83492791u) ^ (numbers.w * 2654435761u));
  return (mixed ^ (mixed >> 15)) & (SOLDIER_HEADS - 1u);
}

// A place by the camera's rows, in the steps of the game's vertex shaders. MOTION_PRECISE empty: for the grass's that have no `precise`.
#ifndef MOTION_PRECISE
#define MOTION_PRECISE precise
#endif
MOTION_PRECISE float4 Clip(float4 place, float4 row0, float4 row1, float4 row2, float4 row3)
{
  MOTION_PRECISE float4 clip = place.x * row0 + place.y * row1;
  clip = clip + place.z * row2;
  clip = clip + place.w * row3;
  return clip;
}

struct MotionVertex {
  MOTION_PRECISE float4 position : SV_Position;  // the game's own, with its jitter
  float3 now : TEXCOORD0;                        // without it: render pixels from the picture's middle (y down) times w, and w
  float3 before : TEXCOORD1;                     // the same of last frame
};
// A soldier's: with what its cut-out reads (motion_unit_pixel.hlsli).
struct SoldierPixel {
  MotionVertex moved;
  nointerpolation uint row : TEXCOORD2;
  float2 texcoord : TEXCOORD3;
};

float3 OnScreen(float4 clip)
{
  return float3(clip.xy * float2(0.5f, -0.5f) * g_render_size, clip.w);
}

MotionVertex MotionOut(float4 position, float4 now, float4 before)
{
  MotionVertex vertex;
  vertex.position = position;
  vertex.now = OnScreen(Clip(now, g_now[0], g_now[1], g_now[2], g_now[3]));
  vertex.before = OnScreen(Clip(before, g_last[0], g_last[1], g_last[2], g_last[3]));
  // What stands still under a still camera: 0 to the last bit, also where the sums aren't `precise`.
  if (all(now == before) && all(g_now[0] == g_last[0]) && all(g_now[1] == g_last[1]) && all(g_now[2] == g_last[2])
      && all(g_now[3] == g_last[3])) {
    vertex.before = vertex.now;
  }
  return vertex;
}

#endif  // SRC_GAMES_TWROMEREMASTERED_MOTION_COMMON_HLSLI_
