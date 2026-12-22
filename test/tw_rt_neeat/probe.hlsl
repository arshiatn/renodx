/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The test's surface for the bridge (rt_neeat.hlsli; NEEAT_BRIDGE: its path, a copy with a fault for the faulty builds): a
// floor of one pixel a metre, torches with the game's smooth fall-off, each blocked in half of the floor's 8 m squares.
// Pick: a frame of picks, votes and all. Truth: every torch at every pixel.
#include NEEAT_BRIDGE

StructuredBuffer<float4> probe_lights : register(t0);   // place, reach
StructuredBuffer<float4> probe_colours : register(t1);
RWStructuredBuffer<float> probe_blocks : register(u0);   // a pixel's light, summed over a block of frames
RWStructuredBuffer<float> probe_squares : register(u1);  // its square, summed over all frames
RWStructuredBuffer<float4> probe_last : register(u2);    // the last ray's: torch, whether visible, light x throughput
cbuffer Probe : register(b0) {
  uint probe_width;
  uint probe_height;
  uint probe_count;
  uint probe_frame;
  uint probe_block;
  uint probe_near;  // near the screen: the tile's list takes part
};

static const float PROBE_THROUGHPUT = 0.5f;

float ProbeLuminance(float3 colour) { return dot(colour, float3(0.2126f, 0.7152f, 0.0722f)); }

struct ProbeSurface {
  float3 position;
  float3 LightAt(uint light) {
    const float3 to_light = probe_lights[light].xyz - position;
    const float light_distance = length(to_light);
    const float falloff = saturate(1.f - light_distance / probe_lights[light].w);
    return probe_colours[light].rgb * (falloff * falloff * max(to_light.y, 0.f) / light_distance);
  }
  // By the torch's place, not its index: the list is shuffled from frame to frame.
  bool Sees(uint light) {
    RTXDI_RandomSamplerState hash;
    hash.seed = asuint(probe_lights[light].x) ^ ((uint)position.x / 8u) * 73856093u ^ ((uint)position.z / 8u) * 19349663u;
    hash.index = 1u;
    return (RTXDI_murmur3(hash) & 1u) != 0u;
  }
};

ProbeSurface SurfaceAt(uint2 pixel) {
  ProbeSurface surface;
  surface.position = float3(pixel.x + 0.5f, 0.f, pixel.y + 0.5f);
  return surface;
}

[numthreads(8, 8, 1)]
void Pick(uint3 id : SV_DispatchThreadID) {
  if (id.x >= probe_width || id.y >= probe_height) return;
  const ProbeSurface surface = SurfaceAt(id.xy);
  RTXDI_RandomSamplerState rng = RTXDI_InitRandomSampler(id.xy, probe_frame, 7u);
  const LightSampler light_sampler = NeeatSampler(id.xy, probe_near != 0u);
  float light = 0.f;
  float4 last = float4(-1.f, 0.f, 0.f, 0.f);
  for (uint ray = 0u; ray < neeat_rays; ++ray) {
    const NeeatPick pick = NeeatPickLight(light_sampler, surface, neeat_candidates, rng);
    if (pick.light == NEEAT_INVALID_LIGHT_INDEX) continue;
    last = float4(pick.light, 0.f, 0.f, 0.f);
    if (!surface.Sees(pick.light)) continue;
    const float got = ProbeLuminance(NeeatLight(light_sampler, pick, neeat_candidates, neeat_rays, PROBE_THROUGHPUT, rng));
    last.yz = float2(1.f, got * PROBE_THROUGHPUT);
    light += got;
  }
  const uint at = id.y * probe_width + id.x;
  probe_blocks[probe_block * probe_width * probe_height + at] += light;
  probe_squares[at] += light * light;
  probe_last[at] = last;
}

[numthreads(8, 8, 1)]
void Truth(uint3 id : SV_DispatchThreadID) {
  if (id.x >= probe_width || id.y >= probe_height) return;
  const ProbeSurface surface = SurfaceAt(id.xy);
  float3 light = 0.f;
  for (uint torch = 0u; torch < probe_count; ++torch) light += surface.LightAt(torch) * (surface.Sees(torch) ? 1.f : 0.f);
  probe_blocks[id.y * probe_width + id.x] = ProbeLuminance(light);
}
