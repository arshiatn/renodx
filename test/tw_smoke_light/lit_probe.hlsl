/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The smoke that a path's or a reflection's ray meets (src/games/twattila/dlaa_helper/rt_smoke_lit.hlsli) at tests.cpp's places, in the
// passes' own surroundings (rt_path.cs_6_5.hlsl); and rays from the camera through a few cards.
#define REFLECT
#define SMOKE_READ
#define SMOKE_LIT
#include "../../src/games/twattila/dlaa_helper/rt_path.hlsli"

StructuredBuffer<float4> places : register(t0, space9);  // from the camera; Cards: ways
RWStructuredBuffer<float4> results : register(u0, space9);
RWTexture2DArray<float4> filled_light : register(u1, space9);
RWTexture2DArray<float2> filled_all : register(u2, space9);
cbuffer Ramp : register(b0, space9) {
  float ramp_near;
  float ramp_scale;    // the torches' light at a cell, times its view depth in metres: its brightness, without a colour, so that a reader which takes the store for red, green and blue shows
  float ramp_samples;  // the sun's samples; a quarter of them lit
  uint ramp_alone;     // the store of the sun alone
};

// Two rows a place: the torches' share, the sun's, the near plane; the torches' light without shadows.
[numthreads(1, 1, 1)]
void Light(uint3 id : SV_DispatchThreadID) {
  float3 torches;
  results[id.x * 2u] = float4(SmokeShares(places[id.x].xyz, torches), SmokeStoreNear(), 0.f);
  results[id.x * 2u + 1u] = float4(SmokeTorchesAt(places[id.x].xyz), 0.f);
}

// The light of a grey card without the sun and the sky, as a ray from the camera meets it at each place.
[numthreads(1, 1, 1)]
void Lit(uint3 id : SV_DispatchThreadID) {
  const float along = length(places[id.x].xyz);
  results[id.x] = float4(SmokeLit(0.f, places[id.x].xyz / along, along, (SmokeWords)0, 1.f, 0.f, 1.f), 1.f);
}

// What the smoke on a ray sends back, w what it lets through.
[numthreads(64, 1, 1)]
void Cards(uint3 id : SV_DispatchThreadID) {
  float3 light = 0.f;
  const float left = SmokeAlong(0.f, places[id.x].xyz, 5000.f, 0.f, light, 1.f);  // as a mirror's ray
  results[id.x] = float4(light, left);
}

[numthreads(16, 8, 1)]
void Fill(uint3 id : SV_DispatchThreadID) {
  uint3 cells;
  filled_light.GetDimensions(cells.x, cells.y, cells.z);
  if (any(id >= cells)) return;
  const float slice = ((float)id.z + 0.5f) / (float)cells.z;
  const float2 sun_sums = float2(0.25f, 1.f) * ramp_samples;
  const float metres = ramp_near + slice * slice * SMOKE_STORE_RANGE;
  filled_light[id] = (ramp_alone != 0u) ? float4(sun_sums, 0.f, 0.f) : float4(metres * ramp_scale, 0.f, 0.f, sun_sums.x);
  if (ramp_alone == 0u) filled_all[id] = float2((ramp_scale > 0.f) ? 1000.f : 0.f, sun_sums.y);
}
