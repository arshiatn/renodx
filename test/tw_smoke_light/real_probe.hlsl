/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The store with real torches (tests.cpp part 21): a frame's chosen cells added up, the whole store read, and a store of known values for its readers.
Texture2DArray<float4> stored_light : register(t0, space9);
Texture2DArray<float2> stored_all : register(t1, space9);
StructuredBuffer<uint4> chosen : register(t2, space9);  // cells
RWStructuredBuffer<float4> results : register(u0, space9);
RWTexture2DArray<float4> filled_light : register(u1, space9);
RWTexture2DArray<float2> filled_all : register(u2, space9);
cbuffer Numbers : register(b0, space9) {
  uint3 number_cells;  // the store's
  uint number_block;   // Add: the block of frames
  float3 fill_base;
  uint number_chosen;
  float3 fill_slope;   // red grows across the picture, green down it, blue with the slices
  float fill_samples;  // 0: another number in each cell
};
static const float4 GAME_UNIT = float4(64.f, 64.f, 64.f, 1.f);  // the store holds the light x 1 / 64

// Two rows a cell: the light and the sun; their samples, the square of the brightness, the frames.
[numthreads(64, 1, 1)]
void Add(uint3 id : SV_DispatchThreadID) {
  if (id.x >= number_chosen) return;
  const uint4 cell = uint4(chosen[id.x].xyz, 0u);
  const float4 light = stored_light.Load(cell) * GAME_UNIT;
  const uint row = (number_block * number_chosen + id.x) * 2u;
  results[row] += light;
  results[row + 1u] += float4(stored_all.Load(cell), light.x * light.x, 1.f);
}

[numthreads(16, 8, 1)]
void Whole(uint3 id : SV_DispatchThreadID) {
  if (any(id >= number_cells)) return;
  const uint row = ((id.z * number_cells.y + id.y) * number_cells.x + id.x) * 2u;
  results[row] = stored_light.Load(uint4(id, 0u)) * GAME_UNIT;
  results[row + 1u] = float4(stored_all.Load(uint4(id, 0u)), 0.f, 0.f);
}

[numthreads(16, 8, 1)]
void Fill(uint3 id : SV_DispatchThreadID) {
  if (any(id >= number_cells)) return;
  const float3 colour = fill_base + fill_slope * ((float3(id) + 0.5f) / float3(number_cells));
  const float samples = (fill_samples > 0.f) ? fill_samples : 0.25f + 0.75f * frac(dot(float3(id), float3(0.618034f, 0.414214f, 0.732051f)));
  filled_light[id] = float4(dot(colour, float3(0.2126f, 0.7152f, 0.0722f)), 0.5f * (colour.r - colour.b), 0.5f * colour.g - 0.25f * (colour.r + colour.b), 0.f) * samples / GAME_UNIT;
  filled_all[id] = float2(samples, 0.f);
}
