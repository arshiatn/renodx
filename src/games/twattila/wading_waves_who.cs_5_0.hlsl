/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Waves Around Wading Units: who pushes the water in this frame, by the soldiers' records (soldier_past.hlsli; this frame's blocks and states, the
// states at t4). NVIDIA WaveWorks' rule (ocean_renderer.cpp addLocalWavesDisturbances): each body once, where it stands, by the way it walked in
// the frame. A man is drawn as several meshes, each a record at the same place: WHO_FIRST finds the lowest record of each place, WHO_PUSH lets
// that one push.
#include "./soldier_past.hlsli"

static const uint WHO_FIRST = 0u;
static const uint WHO_PUSH = 1u;
static const uint WHO_CELLS = 262144u;  // a power of two
static const float DEEPEST_ROOT = 2.f;  // metres under the water: whoever is deeper is under a bridge's or a bank's water, not in it
static const uint MAP_TEXELS = 512u;

// wading_waves.hpp WhoConstants.
cbuffer Who : register(b1) {
  float2 map_corner;    // of last frame's map of the water's height, metres of the world
  float map_side;       // metres; 0: no map
  float map_eye;        // the eye's height in that frame
  int2 window;          // the field's first cell in this frame
  float metres_a_cell;
  float push_a_metre;   // PushOf
  uint who_phase;
  float time_step;
  float map_heights;    // metres its depths 0 to 1 stand for, the eye at 0.5
  uint most_pushes;
};

Texture2D<float> water_height : register(t13);  // from straight above, the highest water; 0: none

RWBuffer<uint> first_of_place : register(u0);
RWStructuredBuffer<float4> pushes : register(u1);  // wading_waves_quad.vs `places`
RWByteAddressBuffer arguments : register(u2);      // DrawInstancedIndirect's: the count at byte 4

// By their bits: the compiler may take a comparison with itself for true.
bool Finite(float3 value) {
  return all((asuint(value) & 0x7F800000u) != 0x7F800000u);
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint in_block : SV_GroupIndex) {
  if (in_block >= SoldierBlockRecords(soldier_blocks[group.x])) return;
  // Not SoldierVelocity: one who stands keeps the velocity he had before.
  const uint4 state = soldier_past_states[id.x * SOLDIER_STATE_TEXELS];
  if ((state.w & (SOLDIER_PLACED | SOLDIER_STOOD)) != SOLDIER_PLACED) return;
  const uint4 rows[3] = {soldier_records[id.x * 4u], soldier_records[id.x * 4u + 1u], soldier_records[id.x * 4u + 2u]};
  const float3 place = SoldierPlace(rows);
  const float3 velocity = asfloat(state.xyz);
  if (!Finite(place) || !Finite(velocity)) return;
  const float way = length(velocity.xz) * time_step;
  if (!(way > 0.f && way <= SOLDIER_FASTEST * time_step) || !(map_side > 0.f)) return;
  const float2 in_map = (place.xz - map_corner) / map_side;
  if (any(in_map < 0.f) || any(in_map >= 1.f)) return;
  const float depth = water_height.Load(int3(int2(in_map * float(MAP_TEXELS)), 0));
  const float under = (depth - 0.5f) * map_heights + map_eye - place.y;
  if (depth == 0.f || under < 0.f || under > DEEPEST_ROOT) return;

  // [Jarzynski, Olano, "Hash Functions for GPU Rendering", JCGT 2020: pcg2d]
  uint2 hash = asuint(place.xz) * 1664525u + 1013904223u;
  hash.x += hash.y * 1664525u;
  hash.y += hash.x * 1664525u;
  hash ^= hash >> 16u;
  hash.x += hash.y * 1664525u;
  const uint cell = (hash.x ^ (hash.x >> 16u)) & (WHO_CELLS - 1u);
  if (who_phase == WHO_FIRST) {
    InterlockedMin(first_of_place[cell], id.x);
  } else if (first_of_place[cell] == id.x) {
    uint at;
    arguments.InterlockedAdd(4u, 1u, at);
    if (at < most_pushes) pushes[at] = float4(place.xz / metres_a_cell - float2(window), way * push_a_metre, 0.f);
  }
}
