/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The bridge to NVIDIA's adaptive light sampling (NEE-AT, RTXPT 303b408, 1.9.0): a surface's torch, picked from the tile's
// list and the list of all torches, both of which learn what really lit something last frame. The sampler is NVIDIA's
// LightSampler.hlsli, compiled unmodified from a local copy (NVIDIA RTX SDKs License; not part of this file); its lists come
// from NVIDIA's LightsBaker.hlsl (rt_neeat_host.hpp). This software contains source code provided by NVIDIA Corporation.
// The picks follow PathTracerNEE.hlsli:80-296 (cited below: PTN), written anew for our surfaces and the game's light.
// Build: -I <RTXPT>\Rtxpt\Shaders and RTXDI's -I (the random numbers), -D TARGET_D3D12; a pass that must not vote (SHaRC's
// training paths) also -D RTXPT_SKIP_NEEAT_FEEDBACK=1 [NV: Config.h:53-60].
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NEEAT_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NEEAT_HLSLI_

#include "Rtxdi/Utils/RandomSamplerState.hlsli"

// What LightSampler.hlsli needs from outside: STATIC_ASSERT (NVIDIA's own Config.h), its debug cross, and its Luminance
// under another name (rt_scene.hlsli has one).
#include "PathTracer/Config.h"
void DebugCross(float3 position, float size, float4 color) {}
#define Luminance NeeatNvidiaLuminance
#include "PathTracer/Lighting/LightSampler.hlsli"
#undef Luminance
// NVIDIA's headers leave this on row_major: back to the compiler's default for the includer's own matrices.
#pragma pack_matrix(column_major)

// What the passes of this frame left (rt_neeat_host.hpp NeeatResources), in a register space of their own.
StructuredBuffer<NEEAT::ControlData> neeat_control : register(t0, space2);
StructuredBuffer<PolymorphicLightInfo> neeat_lights : register(t1, space2);
StructuredBuffer<PolymorphicLightInfoEx> neeat_lights_ex : register(t2, space2);
Buffer<uint> neeat_proxy_counts : register(t3, space2);
Buffer<uint> neeat_proxies : register(t4, space2);
Buffer<uint> neeat_tiles : register(t5, space2);
Buffer<float> neeat_boost : register(t6, space2);
Texture2D<uint> neeat_sky_lights : register(t7, space2);
RWTexture2D<float> neeat_vote_weight : register(u0, space2);
RWTexture2D<uint> neeat_vote_light : register(u1, space2);
// By the DLSS mode (rt_neeat_host.hpp NEEAT_PICKS).
cbuffer NeeatPicks : register(b0, space2) {
  uint neeat_candidates;  // torches looked at for a ray
  uint neeat_rays;        // shadow rays a surface
};

// The tile list's share of the candidates: RTXPT's default [NV: SampleUI.h:213]. It compiles the counts in from it, whether
// or not last frame has votes [NV: Sample.cpp:1318-1326], so not from the control buffer, whose share is 0 without votes.
static const float NEEAT_TILE_SHARE = 0.65f;

// [NV: Utils\StatelessSampleGenerators.hlsli:105, the upper 24 bits of a hash.] Not RTXDI_GetNextRandom: its 23 bits are
// coarser than NVIDIA's list of up to 3 M entries wants (NEEATConfig.h: exact up to 2^24).
float NeeatRandom(inout RTXDI_RandomSamplerState rng) {
  return (float)(RTXDI_murmur3(rng) >> 8u) / 16777216.f;
}

// The sampler for a surface that belongs to render pixel `pixel`. `near_screen`: whether it is close to what the pixel shows
// (LightSampler::IsScreenSpaceCoherentHeuristic over the ray cone; the first surface always), so the tile's list knows it.
LightSampler NeeatSampler(uint2 pixel, bool near_screen) {
  return LightSampler::make(neeat_control, neeat_lights, neeat_lights_ex, neeat_proxy_counts, neeat_proxies, neeat_tiles, neeat_boost,
                            neeat_sky_lights, neeat_vote_weight, neeat_vote_light, pixel, near_screen);
}

struct NeeatPick {
  uint light;       // its index in the light list; NEEAT_INVALID_LIGHT_INDEX: none
  float3 arriving;  // surface.LightAt(light)
  float chance;     // its chance in the list it came from
  bool from_tile;
  float share;  // the kept candidate's part of all candidates' weights
};

// One torch for one ray [NV: PTN:80-160 GenerateLightSample, the counts :467-477 of LightSampler.hlsli]. `surface` has
// float3 LightAt(uint light): what the light gives it unshadowed, 0 for one that must not be picked.
// [OURS: a candidate's weight is that light's brightest channel. RTXPT's is light x the surface's chance to scatter that way
// (PTN:47); its other branch, the whole material's light (PTN:43-45), is this one. The game's light shaders have no such
// chance to ask for; at a path hit (LightArriving) the two are the same.]
// The place for a third list, for path hits off the screen (test arms, none written): a light tree (Falcor's LightBVHSampler
// with the game's own fall-off as its weight), then RTX Remix's light cache, then a grid of ours. Each needs what the two
// here have: a random light of its list for this surface, and the chance of any given light in it for the balance weight.
template <typename Surface>
NeeatPick NeeatPickLight(LightSampler light_sampler, Surface surface, uint candidates, inout RTXDI_RandomSamplerState rng) {
  NeeatPick pick;
  pick.light = NEEAT_INVALID_LIGHT_INDEX;
  pick.arriving = 0.f;
  pick.chance = 0.f;
  pick.from_tile = false;
  pick.share = 0.f;
  if (light_sampler.IsEmpty()) return pick;
  const uint tile_candidates = light_sampler.IsScreenSpaceCoherent ? NEEAT::ComputeCandidateSampleLocalCount(NEEAT_TILE_SHARE, candidates) : 0u;
  float all_weights = 0.f;
  float kept_weight = 0.f;
  [loop]
  for (uint candidate = 0u; candidate < candidates; ++candidate) {
    const bool from_tile = candidate >= candidates - tile_candidates;
    uint light;
    float chance;
    if (from_tile) {
      light = light_sampler.SampleLocal(NeeatRandom(rng), chance);
    } else {
      light = light_sampler.SampleGlobal(NeeatRandom(rng), chance);
    }
    const float3 arriving = surface.LightAt(light);
    const float weight = max(arriving.r, max(arriving.g, arriving.b)) / chance;
    if (!(weight > 0.f)) continue;
    all_weights += weight;
    if (NeeatRandom(rng) * all_weights >= weight) continue;
    kept_weight = weight;
    pick.light = light;
    pick.arriving = arriving;
    pick.chance = chance;
    pick.from_tile = from_tile;
  }
  if (kept_weight > 0.f) pick.share = kept_weight / all_weights;
  return pick;
}

// What a pick whose ray found it visible adds: its light at the surface through the two lists' chances, for one of `rays`
// rays [NV: PTN:216-242, the two lists weighed 1 : 1 (balance heuristic), each over its own candidates; RTXPT works it out
// after the ray too]. The weight against the surface's own rays (PTN:229-236) is 1: no ray can hit a torch
// (LightSampleableByBSDF false). Votes with that light x `throughput` for next frame [NV: PTN:267-281].
float3 NeeatLight(LightSampler light_sampler, NeeatPick pick, uint candidates, uint rays, float throughput, inout RTXDI_RandomSamplerState rng) {
  const uint tile_candidates = light_sampler.IsScreenSpaceCoherent ? NEEAT::ComputeCandidateSampleLocalCount(NEEAT_TILE_SHARE, candidates) : 0u;
  LightSample light_sample = LightSample::make();
  light_sample.LightIndex = pick.light;
  light_sample.SelectionPdf = pick.chance;
  light_sample.FromLocalDistribution = pick.from_tile;
  float own_chance;
  float other_chance;
  float own_count;
  float other_count;
  light_sampler.ComputeLightSelectionPdfs(light_sample, tile_candidates, candidates - tile_candidates, own_chance, other_chance, own_count, other_count);
  const float balance = EvalMIS(RTXPT_NEE_MIS_HEURISTIC, 1.f, own_chance, 1.f, other_chance);
  const float3 light = pick.arriving * (balance / (own_count * own_chance * pick.share * (float)rays));
  if (light_sampler.IsTemporalFeedbackRequired()) {
    light_sampler.InsertFeedbackFromNEE(pick.light, pick.from_tile ? other_chance : own_chance, NeeatNvidiaLuminance(light) * throughput, NeeatRandom(rng));
  }
  return light;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NEEAT_HLSLI_
