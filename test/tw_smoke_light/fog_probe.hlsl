/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The light of the fog before a puff (src/games/twattila/rt_smoke_fog.hlsli) at tests.cpp's puffs, and a store of light with smooth values for it.
#define TWATTILA_SMOKE_LIGHT

// The lit particles' names for the game's fog and its camera.
cbuffer Weather : register(b0, space9) {
  float3 camera_position;
  float g_fog_distance_start;
  float g_fog_distance_strength;
  float g_fog_distance_scale;
  float g_fog_height_bottom;
  float g_fog_height_top;
  float g_fog_height_strength;
  float g_fog_colour_blend;
  float g_fog_clear_distance;
  float probe_fog_strength;
};
static const struct {
  float smoke_torch_level;
  float fog_strength;
} SI = {1.f, probe_fog_strength};
cbuffer Run : register(b1, space9) {
  uint run_first;   // Walk: the first result
  uint run_alone;   // Fill: the store of the sun alone
  float run_waves;  // Fill: how fast its values change
};
#include "../../src/games/twattila/noise.hlsli"

// The walk's random numbers, and the word it asked them with last.
static uint walk_seed = 0u;
float3 SeenWhiteNoise(uint2 pixel, uint seed) {
  walk_seed = seed;
  return WhiteNoise(pixel, seed);
}
#define WhiteNoise SeenWhiteNoise
#include "../../src/games/twattila/rt_smoke_light.hlsli"
#include "../../src/games/twattila/rt_smoke_fog.hlsli"

StructuredBuffer<float4> puffs : register(t0, space9);
RWStructuredBuffer<float4> results : register(u0, space9);
RWStructuredBuffer<float4> squares : register(u1, space9);
RWStructuredBuffer<uint> wholes : register(u2, space9);
RWTexture2DArray<float4> filled_light : register(u3, space9);
RWTexture2DArray<float2> filled_all : register(u4, space9);
RWTexture2DArray<unorm float> filled_age : register(u5, space9);

// 0 to 1 and back at every whole number, without a sine: the processor's is the same.
float Wave(float at) {
  const float part = frac(at);
  return 16.f * part * part * (1.f - part) * (1.f - part);
}

// tests.cpp FogStore's values.
[numthreads(16, 8, 1)]
void Fill(uint3 id : SV_DispatchThreadID) {
  uint3 cells;
  filled_light.GetDimensions(cells.x, cells.y, cells.z);
  if (any(id >= cells)) return;
  const float3 at = ((float3)id + 0.5f) / (float3)cells;
  const float samples = 2.f + 2.f * Wave(at.x + at.z);
  const float2 sun = float2((0.05f + 0.9f * Wave(run_waves * (2.f * at.x + at.y + 2.f * at.z))) * samples, samples);
  const float bright = 4.f + 16.f * Wave(run_waves * (at.x - 2.f * at.y + 3.f * at.z) + 0.25f);
  const float3 colour = float3(bright, 0.3f * bright * (2.f * Wave(at.x + 2.f * at.z) - 1.f), 0.15f * bright * (2.f * Wave(at.y + at.z + 0.5f) - 1.f));
  filled_light[id] = (run_alone != 0u) ? float4(sun, 0.f, 0.f) : float4(colour, sun.x);
  filled_all[id] = float2(2.f * bright, sun.y);
  // The nearest of the 255 steps, as the processor takes it: a card may round to its neighbour itself (within 0.6 of a step, D3D11.3 3.2.3.6), and one step
  // moves a walk's point by up to 0.026 of a cell, over the bar in the store with the large cells.
  filled_age[id] = round(Wave(at.x + at.y + 1.5f * at.z) * 255.f) / 255.f;
}

float2 PixelOf(uint puff) { return float2(puff % 64u, puff / 64u) * float2(60.f, 33.f) + 0.5f; }

// One frame at every puff, and the bits of its distance, which its random numbers hang on: the walk's own, out of its last point's word. A second
// length() of the same puff may end a bit beside it (another order of the three squares), and all twelve points would lie elsewhere.
[numthreads(64, 1, 1)]
void Walk(uint3 id : SV_DispatchThreadID) {
  results[run_first + id.x] = SmokeFogBefore(puffs[id.x].xyz, PixelOf(id.x));
  wholes[id.x] = (walk_seed != 0u) ? (walk_seed ^ (rt_fog_state.w * 16u + SMOKE_FOG_POINTS - 1u)) : asuint(length(puffs[id.x].xyz - camera_position));
}

// Adds one frame to each puff's sums.
[numthreads(64, 1, 1)]
void Mean(uint3 id : SV_DispatchThreadID) {
  const float4 before = SmokeFogBefore(puffs[id.x].xyz, PixelOf(id.x));
  results[id.x] += before;
  squares[id.x] += before * before;
}
