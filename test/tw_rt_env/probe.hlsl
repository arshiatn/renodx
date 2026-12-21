/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's reads of the helper's own rt_env.hlsli: the sky, the density and the draws, into a buffer.
Texture2D<float4> sun : register(t2);
SamplerState alpha_sampler : register(s0);
#include "./rt_env.hlsli"

cbuffer Probe : register(b0) {
  uint count;
  uint seed;
  uint across;  // the draws' numbers stratified in across x across cells (0: white)
  uint uniform_draws;
};

struct Drawn {
  float3 direction;
  float pdf;  // as the draw gives it
  float3 light;
  float asked_pdf;  // EnvPdf of its direction
};

RWStructuredBuffer<float4> lights : register(u5);
RWStructuredBuffer<Drawn> draws : register(u6);

// The even directions tests.cpp makes in doubles (EvenDirection there): a spiral, exact in its height and turn.
float3 EvenDirection(uint index) {
  const float height = 1.f - (float)(index * 2u + 1u) / count;
  float2 turn;
  sincos((float)(index * 2654435769u) * (6.28318531f / 4294967296.f), turn.y, turn.x);
  const float across_axis = sqrt(1.f - height * height);
  return float3(turn.x * across_axis, turn.y * across_axis, height);
}

[numthreads(64, 1, 1)]
void ReadMain(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
  const uint index = (group.y * 1024u + group.x) * 64u + thread;
  const float3 direction = EvenDirection(index);
  lights[index] = float4(EnvEval(direction, 0.f), EnvPdf(direction));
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
  drawn.asked_pdf = EnvPdf(drawn.direction);
  draws[index] = drawn;
}
