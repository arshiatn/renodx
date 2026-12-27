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
RWStructuredBuffer<uint> bytes : register(u1, space9);  // or SmokeEntryStart's answers
RWStructuredBuffer<uint> ages : register(u2, space9);
Texture2DArray<float> stored_ages : register(t1, space9);
RWTexture2DArray<float4> filled_light : register(u3, space9);
RWTexture2DArray<float2> filled_all : register(u4, space9);
RWTexture2DArray<unorm float> filled_age : register(u5, space9);
cbuffer Box : register(b0, space9) {
  uint3 box_first;
  uint3 box_size;
};

static const uint SIDE = 16u;  // pixels a puff, each way

// pcg3d [Jarzynski and Olano 2020, "Hash Functions for GPU Rendering", JCGT 9 (3)].
uint3 SmokeLightRandom(uint3 value) {
  value = value * 1664525u + 1013904223u;
  value.x += value.y * value.z;
  value.y += value.z * value.x;
  value.z += value.x * value.y;
  value ^= value >> 16u;
  value.x += value.y * value.z;
  value.y += value.z * value.x;
  value.z += value.x * value.y;
  return value;
}

// SmokeStoredColour without its cut at 0: parts 3 and 6 follow a copy of the pass whose sharp read is not cut either, and a colour that it takes
// under 0 belongs to the sum.
float3 StoredColour(float3 stored) {
  const float middle = stored.x - 0.1404f * stored.y - 1.4304f * stored.z;  // of red and blue
  return middle + float3(stored.y, 2.f * stored.z, -stored.y);
}

// The store's own light at `world`, moved by up to 2.5 cells each way across the picture, another way each frame, pixel and puff: what parts 2, 3, 6, 7
// and 8 judge the store by (the smoke's reader takes the share out of the store, not the light).
float3 StoredLight(float3 world, float2 pixel) {
  const float4 at = float4(world, 1.f);
  const float depth = dot(at, rt_fog_rows[2]);
  const float2 place = float2(dot(at, rt_fog_rows[0]), dot(at, rt_fog_rows[1])) / max(depth, 1.0002184e-3f) * float2(0.5f, -0.5f) + 0.5f;
  const uint3 random = SmokeLightRandom(uint3(uint2(pixel), rt_fog_state.w ^ asuint(depth)));
  const float2 moved = saturate(place + (((float2)(random.xy >> 8u) * exp2(-24.f)) - 0.5f) * 5.f / (float2)rt_fog_cells.xy);
  const float slice = max(sqrt((depth - rt_fog_grid.x) / rt_fog_grid.y) * rt_fog_grid.z - 0.5f, 0.f);
  const float lower = floor(slice);
  return StoredColour(lerp(t_rt_volume_light.SampleLevel(s_rt_volume_linear, float3(moved, lower), 0.f).rgb,
                           t_rt_volume_light.SampleLevel(s_rt_volume_linear, float3(moved, min(lower + 1.f, rt_fog_grid.z - 1.f)), 0.f).rgb, slice - lower))
         * (asfloat(rt_light_count.y) * SMOKE_TORCH_LEVEL);
}

// Adds one frame's mean over a puff's pixels to its sum: the store's own light.
[numthreads(1, 1, 1)]
void Puffs(uint3 id : SV_DispatchThreadID) {
  float3 light = 0.f;
  for (uint pixel = 0u; pixel < SIDE * SIDE; ++pixel) light += StoredLight(puffs[id.x].xyz, float2(id.x * SIDE + pixel % SIDE, pixel / SIDE) + 0.5f);
  results[id.x] += float4(light / (SIDE * SIDE), 1.f);
}

// The smoke's own reader at a puff (parts 4 and 9 to 13), and the share it took.
[numthreads(1, 1, 1)]
void Smoke(uint3 id : SV_DispatchThreadID) {
  const float4 at = float4(puffs[id.x].xyz, 1.f);
  const float depth = dot(at, rt_fog_rows[2]);
  const float2 place = float2(dot(at, rt_fog_rows[0]), dot(at, rt_fog_rows[1])) / max(depth, 1.0002184e-3f) * float2(0.5f, -0.5f) + 0.5f;
  results[id.x] = float4(SmokeTorchLight(at.xyz, 1.f), SmokeTorchShare(place, depth));
}

// The two averages of that share at a puff, read as the reader reads them, added up over the frames; z the most the reader's share is off
// their quotient, w the frames.
[numthreads(1, 1, 1)]
void Shares(uint3 id : SV_DispatchThreadID) {
  const float4 at = float4(puffs[id.x].xyz, 1.f);
  const float depth = dot(at, rt_fog_rows[2]);
  const float2 place = float2(dot(at, rt_fog_rows[0]), dot(at, rt_fog_rows[1])) / max(depth, 1.0002184e-3f) * float2(0.5f, -0.5f) + 0.5f;
  const float slice = clamp(sqrt((depth - rt_fog_grid.x) / rt_fog_grid.y) * rt_fog_grid.z - 0.5f, 0.f, rt_fog_grid.z - 1.f);
  const float3 lower = float3(place, floor(slice));
  const float3 upper = float3(place, min(lower.z + 1.f, rt_fog_grid.z - 1.f));
  const float arrives = lerp(t_rt_volume_light.SampleLevel(s_rt_volume_linear, lower, 0.f).x, t_rt_volume_light.SampleLevel(s_rt_volume_linear, upper, 0.f).x, slice - lower.z);
  const float whole = lerp(t_rt_volume_all.SampleLevel(s_rt_volume_linear, lower, 0.f).x, t_rt_volume_all.SampleLevel(s_rt_volume_linear, upper, 0.f).x, slice - lower.z);
  const float off = (whole > 1e-3f) ? abs(SmokeTorchShare(place, depth) - saturate(arrives / whole)) : 0.f;
  results[id.x] = float4(results[id.x].xy + float2(arrives, whole), max(results[id.x].z, off), results[id.x].w + 1.f);
}

// The sun's share by the smoke's own reader; a quarter is the surface's behind the puff.
[numthreads(1, 1, 1)]
void Sun(uint3 id : SV_DispatchThreadID) { results[id.x] = float4(SmokeSunShare(puffs[id.x].xyz, 0.25f), 0.f, 0.f, 1.f); }

// Shares' for the sun: its share and its samples.
[numthreads(1, 1, 1)]
void SunShares(uint3 id : SV_DispatchThreadID) {
  const float4 world = float4(puffs[id.x].xyz, 1.f);
  const float depth = dot(world, rt_fog_rows[2]);
  const float4 at = SmokeStorePlace(float2(dot(world, rt_fog_rows[0]), dot(world, rt_fog_rows[1])) / max(depth, 1.0002184e-3f) * float2(0.5f, -0.5f) + 0.5f, depth);
  const float2 sun = float2(SmokeStored(at).w, SmokeStoredSamples(at).y);
  const float off = (sun.y > 1e-3f) ? abs(SmokeSunShare(world.xyz, 0.f) - saturate(sun.x / sun.y)) : 0.f;
  results[id.x] = float4(results[id.x].xy + sun, max(results[id.x].z, off), results[id.x].w + 1.f);
}

// The listed lights at a puff with nothing of the store: what the smoke without one must have.
[numthreads(1, 1, 1)]
void Plain(uint3 id : SV_DispatchThreadID) { results[id.x] = float4(RtLocalLightAt(puffs[id.x].xyz) * SMOKE_TORCH_LEVEL, 1.f); }

// The table's 25,601 starts by the reader's own word.
[numthreads(64, 1, 1)]
void Starts(uint3 id : SV_DispatchThreadID) { bytes[id.x] = SmokeEntryStart(id.x); }

// Two sums over the store's bits, each cell's by its place, one over the light's without shadows and one over the sun's share and its samples.
[numthreads(8, 8, 1)]
void Bytes(uint3 id : SV_DispatchThreadID) {
  if (any(id >= rt_fog_cells.xyz)) return;
  const uint4 texel = asuint(t_rt_volume_light.Load(uint4(id, 0u)));
  const uint3 mixed = SmokeLightRandom(SmokeLightRandom(texel.xyz) ^ SmokeLightRandom(id));
  uint before;
  InterlockedAdd(bytes[0], mixed.x, before);
  InterlockedAdd(bytes[1], mixed.y ^ mixed.z, before);
  InterlockedAdd(bytes[2], SmokeLightRandom(SmokeLightRandom(asuint(t_rt_volume_all.Load(uint4(id, 0u))).xxx) ^ SmokeLightRandom(id)).x, before);
  // The sun's two numbers, wherever they stand.
  const uint2 sun = ((rt_fog_state.x & 8u) != 0u) ? texel.xy : uint2(texel.w, asuint(t_rt_volume_all.Load(uint4(id, 0u)).y));
  InterlockedAdd(bytes[3], SmokeLightRandom(SmokeLightRandom(sun.xyx) ^ SmokeLightRandom(id)).x, before);
}

// A dark store at full age with the box's cells lit.
[numthreads(16, 8, 1)]
void Fill(uint3 id : SV_DispatchThreadID) {
  uint3 cells;
  filled_light.GetDimensions(cells.x, cells.y, cells.z);
  if (any(id >= cells)) return;
  const float lit = (all(id >= box_first) && all(id < box_first + box_size)) ? 1.f : 0.f;
  filled_light[id] = float4(lit, 0.5f * lit, 0.25f * lit, 1.f);
  filled_all[id] = lit;
  filled_age[id] = 1.f;
}

// The box's cells as stored, w the light without shadows.
[numthreads(64, 1, 1)]
void Region(uint3 id : SV_DispatchThreadID) {
  if (id.x >= box_size.x * box_size.y * box_size.z) return;
  const uint4 cell = uint4(box_first + uint3(id.x % box_size.x, id.x / box_size.x % box_size.y, id.x / (box_size.x * box_size.y)), 0u);
  results[id.x] = float4(t_rt_volume_light.Load(cell).rgb, t_rt_volume_all.Load(cell).x);
}

// Each slice's sum of the ages as stored, in 1 / 32640: whole numbers for 8 bits, and 480 x 270 cells stay below 2^32.
[numthreads(8, 8, 1)]
void Ages(uint3 id : SV_DispatchThreadID) {
  if (any(id >= rt_fog_cells.xyz)) return;
  uint before;
  InterlockedAdd(ages[id.z], (uint)round(stored_ages.Load(uint4(id, 0u)) * 32640.f), before);
}
