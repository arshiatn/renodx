/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's reads of the helper's own rt_env.hlsli, the sky, the density, the draws and a receiver's factor, into a buffer;
// and the maps the test makes itself. open_sky.hlsli: rt_path.hlsli's AmbientCube and OpenSky, cut out of it by the test.
Texture2DArray<float4> packed : register(t1);  // env_map's faces, texel by texel
Texture2D<float4> sun : register(t2);
SamplerState alpha_sampler : register(s0);
#include "./rt_env.hlsli"
#include "./open_sky.hlsli"

cbuffer Probe : register(b0) {
  uint count;
  uint seed;
  uint across;  // the draws' numbers stratified in across x across cells (0: white)
  uint uniform_draws;
  uint bounces;  // ReadMain: the diffuse bounces behind the path
  uint pattern;  // PatternMain: tests.cpp's Pattern
  uint mip;      // PatternMain's, UnpackMain's
  uint face;     // UnpackMain's
};

struct Drawn {
  float3 direction;
  float pdf;
  float3 light;
  float unused;
};

RWTexture2DArray<float4> made : register(u1);
RWStructuredBuffer<float4> lights : register(u5);
RWStructuredBuffer<Drawn> draws : register(u6);

// The even directions tests.cpp makes in doubles (EvenDirection there), a spiral, exact in its height and turn; from `count`
// on the six axes, +x, -x, +y, -y, +z, -z.
float3 Direction(uint index) {
  if (index >= count) {
    const uint side = (index - count) % 6u;
    float3 axis = 0.f;
    axis[side >> 1] = ((side & 1u) != 0u) ? -1.f : 1.f;
    return axis;
  }
  const float height = 1.f - (float)(index * 2u + 1u) / count;
  float2 turn;
  sincos((float)(index * 2654435769u) * (6.28318531f / 4294967296.f), turn.y, turn.x);
  const float across_axis = sqrt(1.f - height * height);
  return float3(turn.x * across_axis, turn.y * across_axis, height);
}

[numthreads(64, 1, 1)]
void ReadMain(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
  const uint index = (group.y * 1024u + group.x) * 64u + thread;
  const float3 direction = Direction(index);
  lights[index] = float4(EnvEval(direction, EnvMip(bounces)), EnvPdf(direction));
}

[numthreads(64, 1, 1)]
void ReceiverMain(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
  const uint index = group.x * 64u + thread;
  const float3 normal = Direction(index);
  lights[index] = float4(EnvReceiver(normal, OpenSky(normal)), 0.f);
}

// NVIDIA's sky for the places that send no ray; w: what every read of the map is multiplied by.
[numthreads(64, 1, 1)]
void PlaneMain(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
  const uint index = group.x * 64u + thread;
  lights[index] = float4(EnvPlane(Direction(index)), env_fit[0].scale);
}

[numthreads(64, 1, 1)]
void DrawMain(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
  const uint index = (group.y * 1024u + group.x) * 64u + thread;
  // PCG3D [Jarzynski & Olano 2020, "Hash Functions for GPU Rendering"].
  uint3 hash = uint3(index, seed, 0x9E3779B9u) * 1664525u + 1013904223u;
  hash.x += hash.y * hash.z;
  hash.y += hash.z * hash.x;
  hash.z += hash.x * hash.y;
  hash ^= hash >> 16;
  hash.x += hash.y * hash.z;
  hash.y += hash.z * hash.x;
  float2 random = float2(hash.xy >> 8) / 16777216.f;
  if (across != 0u) random = (float2(index % across, index / across) + random) / across;
  Drawn drawn;
  if (uniform_draws != 0u) {
    const float height = 1.f - 2.f * random.x;
    float2 turn;
    sincos(random.y * 6.28318531f, turn.y, turn.x);
    drawn.direction = float3(turn * sqrt(1.f - height * height), height);
    drawn.pdf = 1.f / 12.5663706f;
    drawn.light = EnvEval(drawn.direction, 0.f);
  } else {
    const EnvLightSample toward_sky = EnvSample(random);
    drawn.direction = toward_sky.direction;
    drawn.pdf = toward_sky.pdf;
    drawn.light = toward_sky.light;
  }
  drawn.unused = 0.f;
  draws[index] = drawn;
}

// A texel of the RGBA16F cube at `mip`, by the pattern: 0: a colour for each face and MIP, one BC6U holds exactly; 1: blocks of 4 x 4, each a grey
// ramp of 16 even steps of the half in shuffled places; 2: 1, the face's first texel 100.
[numthreads(8, 8, 1)]
void PatternMain(uint3 id : SV_DispatchThreadID) {
  float light = 1.f;
  if (pattern == 0u) {
    light = f16tof32(31u * (496u + mip * 6u + id.z) + 15u);
  } else if (pattern == 1u) {
    const uint block = (id.x >> 2) * 73u + (id.y >> 2) * 4801u + id.z * 1000003u;
    const uint place = (((id.y & 3u) * 4u + (id.x & 3u)) * 7u + block % 16u) & 15u;
    light = f16tof32(4096u + block * 1031u % 20000u + (block * 787u % 3000u * place + 7u) / 15u);
  } else if (all(id.xy == 0u)) {
    light = 100.f;
  }
  made[id] = float4(light.xxx, 1.f);
}

[numthreads(8, 8, 1)]
void UnpackMain(uint3 id : SV_DispatchThreadID) {
  uint side;
  uint height;
  uint faces;
  uint mips;
  packed.GetDimensions(mip, side, height, faces, mips);
  lights[id.y * side + id.x] = packed.Load(int4(id.xy, face, mip));
}
