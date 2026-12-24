/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The smoke's own reader (src/games/twattila/rt_smoke_light.hlsli) at tests.cpp's puffs. A fault's build takes a changed copy of it
// (READER_FILE).
static const struct {
  float smoke_torch_level;
} SI = {1.f};
#define TWATTILA_SMOKE_LIGHT
#if !defined(READER_FILE)
#define READER_FILE "../../src/games/twattila/rt_smoke_light.hlsli"
#endif
#include READER_FILE

StructuredBuffer<float4> puffs : register(t0, space9);
RWStructuredBuffer<float4> results : register(u0, space9);
RWStructuredBuffer<uint> bytes : register(u1, space9);
RWStructuredBuffer<uint> ages : register(u2, space9);
Texture2DArray<float> stored_ages : register(t1, space9);

static const uint SIDE = 16u;  // pixels a puff, each way

// Adds one frame's mean over a puff's pixels to its sum.
[numthreads(1, 1, 1)]
void Puffs(uint3 id : SV_DispatchThreadID) {
  float3 light = 0.f;
  for (uint pixel = 0u; pixel < SIDE * SIDE; ++pixel) {
    light += SmokeTorchLight(puffs[id.x].xyz, float2(id.x * SIDE + pixel % SIDE, pixel / SIDE) + 0.5f, 1.f);
  }
  results[id.x] += float4(light / (SIDE * SIDE), 1.f);
}

// Two sums over the store's bits, each cell's by its place.
[numthreads(8, 8, 1)]
void Bytes(uint3 id : SV_DispatchThreadID) {
  if (any(id >= rt_fog_cells.xyz)) return;
  const uint4 texel = asuint(t_rt_volume_light.Load(uint4(id, 0u)));
  const uint3 mixed = SmokeLightRandom(SmokeLightRandom(texel.xyz) ^ SmokeLightRandom(id));
  uint before;
  InterlockedAdd(bytes[0], mixed.x, before);
  InterlockedAdd(bytes[1], mixed.y ^ mixed.z, before);
}

// Each slice's sum of the ages as stored, in 1 / 32640: whole numbers for 8 bits, and 480 x 270 cells stay below 2^32.
[numthreads(8, 8, 1)]
void Ages(uint3 id : SV_DispatchThreadID) {
  if (any(id >= rt_fog_cells.xyz)) return;
  uint before;
  InterlockedAdd(ages[id.z], (uint)round(stored_ages.Load(uint4(id, 0u)) * 32640.f), before);
}
