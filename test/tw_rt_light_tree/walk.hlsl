/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp proofs B and C: many walks through the light tree against every torch's light, no walls. TREE_FILE: rt_light_tree.hlsli
// or a copy with a planted fault. ONE_COUNT: the planted fault that weighs every candidate over all of them.
#ifndef TREE_FILE
#define TREE_FILE "../../src/games/twattila/dlaa_helper/rt_light_tree.hlsli"
#endif
#include "../../src/games/twattila/torch_falloff.hlsli"
#include TREE_FILE

struct Point {
  float3 place;  // from the eye
  float random;  // its own part of every walk's random number
  float3 normal;
  float unused;
};
struct Torch {  // dlaa_bridge.h RtLight, its place from the eye
  float3 place;
  float reach;
  float3 colour;
  uint kind;
};
struct Pick {
  uint torch;
  float chance;
};

cbuffer Constants : register(b0) {
  uint first_point;
  uint torch_count;
};
StructuredBuffer<Point> points : register(t0);
StructuredBuffer<Torch> torches : register(t1);
RWStructuredBuffer<float> truths : register(u0);   // a point's light of all torches
RWStructuredBuffer<float> sums : register(u1);     // a thread's 64 walks: light / chance
RWStructuredBuffer<Pick> picks : register(u2);     // of a thread's first walk

static const uint THREADS = 64u;  // a point's
static const uint WALKS = 64u;    // a thread's
static const uint NEW_THREADS = 16u;  // the last ones: they keep a pick from the newcomers' tree

float LightOf(uint index, Point surface) {
  const Torch torch = torches[index];
  const float3 to_torch = torch.place - surface.place;
  const float light_distance = length(to_torch);
  const bool linear_falloff = (torch.kind & 1u) != 0u;
  float falloff = max(1.f - light_distance / torch.reach, 0.f);
  if (!linear_falloff) falloff *= falloff;
  if ((torch.kind & TORCH_REAL) != 0u) falloff = TorchFalloff(linear_falloff, light_distance, torch.reach);
  const float cosine = all(surface.normal == 0.f) ? 1.f : saturate(dot(surface.normal, to_torch / light_distance));
  return dot(torch.colour, float3(0.2126f, 0.7152f, 0.0722f)) * falloff * cosine;
}

[numthreads(THREADS, 1, 1)]
void AllTorches(uint3 id : SV_DispatchThreadID) {
  const Point surface = points[id.x];
  float light = 0.f;
  for (uint index = 0u; index < torch_count; ++index) light += LightOf(index, surface);
  truths[id.x] = light;
}

// A group a point. Each walk looks at three torches of the last cut and at one of those that came since (rt_neeat.hlsli NeeatPickLight).
[numthreads(THREADS, 1, 1)]
void Walks(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
  const uint index = first_point + group.x;
  const Point surface = points[index];
  float sum = 0.f;
  for (uint walk = 0u; walk < WALKS; ++walk) {
    for (uint candidate = 0u; candidate < 4u; ++candidate) {
      const bool of_newcomers = candidate == 3u;
      const float set_count = of_newcomers ? 1.f : 3.f;
      const float place = float(thread * WALKS + walk) + surface.random;
      const float random = (of_newcomers ? place : (place + float(candidate * THREADS * WALKS)) / 3.f) / float(THREADS * WALKS);
      float chance = 0.f;
      const uint torch = LightTreePick(of_newcomers ? LIGHT_TREE_NEW_ROOT : 0u, surface.place, surface.normal, random, chance);
#if defined(ONE_COUNT)
      const float weight = 1.f / 4.f;
#else
      const float weight = 1.f / set_count;
#endif
      if (torch != NO_TREE_LIGHT) sum += LightOf(torch, surface) / chance * weight;
      if (walk == 0u && candidate == (thread >= THREADS - NEW_THREADS ? 3u : thread % 3u)) {
        Pick pick;
        pick.torch = torch;
        pick.chance = chance;
        picks[index * THREADS + thread] = pick;
      }
    }
  }
  sums[index * THREADS + thread] = sum;
}
