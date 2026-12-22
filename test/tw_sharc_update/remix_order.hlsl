/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The second loop of tests.cpp part 2: RTX Remix's update written from its own order alone [dxvk-remix a437ee8c
// sharc_integrator_utilities.slangh:94-154, :195-226, :265-364; integrator_indirect.slangh:954-974, :1410-1509], with its own
// rays, points, directions and numbers; NVIDIA's SHaRC header and the scene are all it shares with the helper's.
#define HASH_GRID_ENABLE_64_BIT_ATOMICS 1
#define SHARC_UPDATE 1
#define SHARC_PROPAGATION_DEPTH 2
#define SHARC_SEPARATE_EMISSIVE 1
#include "SharcCommon.h"
#include "./room.hlsli"

RaytracingAccelerationStructure scene : register(t0);
ByteAddressBuffer position_pool : register(t18);
RWStructuredBuffer<uint64_t> sharc_keys : register(u6);
RWStructuredBuffer<SharcAccumulationData> sharc_accumulated : register(u7);
RWStructuredBuffer<SharcPackedData> sharc_resolved : register(u8);
cbuffer Own : register(b1, space7) {
  float4 own_lens;      // the picture's half width and height at 1 m, its size in pixels
  float4 own_torch;     // its place and reach
  float4 own_grid;      // the block's jitter, its pixels, the cache's scene scale
  uint own_seed;
  uint own_torch_room;  // 1: the torch lights the room, not the formula
  float own_torch_light;
  float own_torch_size;
};

// Counter-based numbers (Jarzynski and Olano 2020, "Hash Functions for GPU Rendering", pcg4d), no two alike in a run: a
// generator of 32 bits repeats itself over the 4e10 numbers of a room, and its seeds then scatter less than they err.
static uint4 random_at;
float Next() {
  uint4 v = random_at * 1664525u + 1013904223u;
  v.x += v.y * v.w;
  v.y += v.z * v.x;
  v.z += v.x * v.y;
  v.w += v.y * v.z;
  v ^= v >> 16u;
  v.x += v.y * v.w;
  v.y += v.z * v.x;
  v.z += v.x * v.y;
  v.w += v.y * v.z;
  ++random_at.w;
  return float(v.z >> 8u) / 16777216.f;
}

float3 Ball() {
  const float z = 1.f - 2.f * Next();
  const float turn = 6.28318531f * Next();
  return float3(sqrt(max(0.f, 1.f - z * z)) * float2(cos(turn), sin(turn)), z);
}

float3 TorchAt(float3 position, float3 normal) {
  const float3 way = own_torch.xyz - position;
  const float far = length(way);
  const float slope = dot(normal, way) / far;
  if (far >= own_torch.w || slope <= 0.f) return 0.f;
  // A point of the torch's sphere, even over the angle it covers: of the directions inside its cone, by rejection.
  const float edge = sqrt(1.f - own_torch_size * own_torch_size / (far * far));
  const float height = edge + (1.f - edge) * Next();
  float3 side = Ball();
  side = normalize(side - way * (dot(side, way) / (far * far)));
  const float3 aim = way / far * height + side * sqrt(max(0.f, 1.f - height * height));
  const float middle = dot(aim, way);
  const float reach = middle - sqrt(max(0.f, middle * middle - far * far + own_torch_size * own_torch_size));
  RayDesc ray = {position + normal * 1e-4f, 0.f, aim, reach - min(0.5f, 0.5f * reach)};
  RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, 0xFF, ray);
  while (query.Proceed()) {
  }
  const float fade = 1.f - far / own_torch.w;
  return (query.CommittedStatus() == COMMITTED_NOTHING) ? own_torch_light * fade * fade * slope : 0.f;
}

[numthreads(8, 8, 1)]
void main(uint3 cell : SV_DispatchThreadID) {
  const float2 place = floor((float2(cell.xy) + own_grid.xy) * own_grid.z);
  if (any(place >= own_lens.zw)) return;
  random_at = uint4(own_seed ^ 0x5bd1e995u, cell.xy, 0u);
  SharcParameters params;
  params.hashGridParameters.cameraPosition = 0.f;
  params.hashGridParameters.logarithmBase = 2.f;
  params.hashGridParameters.sceneScale = own_grid.w;
  params.hashGridParameters.levelBias = 0.f;
  params.hashGridData.capacity = 1u << 22u;
  params.hashGridData.hashEntriesBuffer = sharc_keys;
  params.radianceScale = 1000.f;
  params.accumulationBuffer = sharc_accumulated;
  params.resolvedBuffer = sharc_resolved;
  SharcState state;
  SharcInit(state);
  const float2 lens = (place + 0.5f) / own_lens.zw * 2.f - 1.f;
  RayDesc ray = {float3(0.f, 0.f, 0.f), 0.f, normalize(float3(lens.x * own_lens.x, -lens.y * own_lens.y, 1.f)), 1e6f};
  for (uint bounce = 0u; bounce <= 4u; ++bounce) {
    RayQuery<RAY_FLAG_NONE> query;
    query.TraceRayInline(scene, RAY_FLAG_NONE, 0xFF, ray);
    while (query.Proceed()) {
    }
    float3 light = room_sky;
    float3 position = 0.f;
    float3 normal = 0.f;
    const bool met = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    if (met) {
      const uint at = query.CommittedPrimitiveIndex() * 36u;
      const float3 a = asfloat(position_pool.Load3(at));
      const float3 b = asfloat(position_pool.Load3(at + 12u));
      const float3 c = asfloat(position_pool.Load3(at + 24u));
      const float2 share = query.CommittedTriangleBarycentrics();
      position = a + (b - a) * share.x + (c - a) * share.y;
      normal = normalize(cross(b - a, c - a));
      normal *= -sign(dot(normal, ray.Direction));
      light = (bounce == 0u) ? 0.f : ((own_torch_room != 0u) ? room_colour * TorchAt(position, normal) : RoomLight(position));
    }
    // clampUpdateRadiance against the nearest earlier voxel.
    if (state.pathLength > 0u) {
      const SharcVoxelData last = SharcGetVoxelData(params.resolvedBuffer, state.cacheIndices[0]);
      const float most = SharcRadianceLuma(last.accumulatedRadiance) * 100.f;
      const float now = SharcLuma(light * state.sampleWeights[0]);
      if (last.accumulatedSampleNum > 0.f && most > 1e-4f && now > most) light *= most / now;
    }
    if (!met) {
      SharcUpdateMiss(params, state, light);
      return;
    }
    SharcHitData hit;
    hit.positionWorld = position;
    hit.normalWorld = normal;
    hit.emissive = light;
    if (!SharcUpdateHit(params, state, hit, 0.f, Next())) return;
    SharcSetThroughput(state, room_colour);
    // A cosine-weighted direction: a point of the ball that touches the surface.
    ray.Origin = position + normal * 1e-4f;
    ray.Direction = normalize(normal + Ball() * 0.99999f);
  }
}
