/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The test's trace: every texture read once a frame as a hit reads it (dlaa_helper/rt_hit_textures.hlsli), and what came back.
#include "../../src/games/twattila/dlaa_helper/rt_hit_textures.hlsli"

struct Seen {
  float4 value;
  uint found;
  uint first_mip;
  uint2 unused;
};
RWStructuredBuffer<Seen> seen : register(u0);
SamplerState linear_wrap : register(s0);
cbuffer Constants : register(b0) {
  uint first_id;
  uint count;
  uint view_first;  // the ids in view: read at `unit_level`; the others not at all where `view_count` is not 0
  uint view_count;
  float unit_level;
};

[numthreads(64, 1, 1)]
void main(uint3 thread : SV_DispatchThreadID) {
  if (thread.x >= count) return;
  const uint id = first_id + thread.x;
  Seen result = (Seen)0;
  if (view_count == 0u || (id >= view_first && id < view_first + view_count)) {
    result.found = ReadHitTexture(id, linear_wrap, 0.5f, unit_level, result.value) ? 1u : 0u;
    CountHitTexture(id, unit_level);
    result.first_mip = hit_texture_table[id].first_mip;
  }
  seen[thread.x] = result;
}
