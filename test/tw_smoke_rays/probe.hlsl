/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's kernels: the shipped files themselves, and a pass over a list of rays that calls the shipped functions.
#if defined(PROBE_MAKE)
#include "../../src/games/twattila/rt_smoke_cards.cs_5_0.hlsl"
#elif defined(PROBE_BOXES)
#include "../../src/games/twattila/dlaa_helper/rt_smoke_boxes.cs_6_5.hlsl"
#else
#define SMOKE_READ
#define main ShadeMain
#include "../../src/games/twattila/dlaa_helper/rt_di_shade.hlsl"
#undef main

struct ProbeWords {  // a quad's words, read as the rays read them
  float4 cell;
  float4 next_mix_opacity;
  float4 radius_pivot;  // and the light of its own
  uint4 picture_kind;
};
RWStructuredBuffer<float> light_left : register(u0, space7);
RWStructuredBuffer<ProbeWords> words_read : register(u1, space7);
StructuredBuffer<float4> origins : register(t0, space7);  // w: which of tests.cpp's fires the ray belongs to
cbuffer Probe : register(b0, space7) {
  float4 probe_place;   // the sun's direction, or the torch's place
  uint ask_mode;      // 0 the sun's ray, 1 a torch's, 2 a torch's by chance, the mean of `probe_frames`
  uint probe_frames;    // 64 of them a dispatch, from `probe_turn` on
  uint probe_quads;
  uint probe_first;     // the quads' first word
  uint probe_turn;
};

[numthreads(64, 1, 1)]
void Words(uint3 id : SV_DispatchThreadID) {
  if (id.x >= probe_quads) return;
  const SmokeWords smoke = SmokeWordsAt(probe_first + id.x * 6u);
  ProbeWords read;
  read.cell = smoke.cell;
  read.next_mix_opacity = float4(smoke.next_cell, smoke.mix, smoke.opacity);
  read.radius_pivot = float4(smoke.radius, smoke.pivot, smoke.own_light);
  read.picture_kind = uint4(smoke.picture, smoke.kind, 0u, 0u);
  words_read[id.x] = read;
}

[numthreads(8, 8, 1)]
void Rays(uint3 id : SV_DispatchThreadID) {
  const uint at = id.y * 64u + id.x;
  const float3 origin = origins[at].xyz;
  if (ask_mode == 0u) {
    light_left[at] = SmokeTransmittance(origin, probe_place.xyz, 1000.f);
    return;
  }
  const uint fire = (uint)origins[at].w;
  const float3 place = probe_place.xyz + float3(float(fire % 16u), 0.f, float(fire / 16u)) * 100.f;
  const float3 to_light = place - origin;
  if (ask_mode == 1u) {
    light_left[at] = SmokeAlong(origin, normalize(to_light), VisibilityReach(length(to_light), SHADE_RAY_OFFSET), place);
    return;
  }
  float sum = 0.f;
  for (uint turn = probe_turn; turn < probe_turn + 64u; ++turn) {
    sum += TorchSmokeLeft(origin, place, uint4(id.xy, turn, DIM_SMOKE_TORCH));
  }
  light_left[at] = (probe_turn == 0u ? 0.f : light_left[at]) + sum / float(probe_frames);
}
#endif
