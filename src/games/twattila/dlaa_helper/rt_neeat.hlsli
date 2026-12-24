/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The bridge to NVIDIA's adaptive light sampling (NEE-AT, RTXPT 303b408, 1.9.0): a surface's torch, picked from the tile's
// list and the list of all torches, both of which learn what really lit something last frame. The sampler is NVIDIA's
// LightSampler.hlsli, compiled unmodified from a local copy (NVIDIA RTX SDKs License; not part of this file); its lists come
// from NVIDIA's LightsBaker.hlsl (rt_neeat_host.hpp). This software contains source code provided by NVIDIA Corporation.
// The picks follow PathTracerNEE.hlsli:80-296 (cited below: PTN), written anew for our surfaces and the game's light.
// Before it: rt_camera.hlsli (the firefly filter's thresholds and the picks of a request, b3).
// Build: -I <RTXPT>\Rtxpt\Shaders and RTXDI's -I (the random numbers), -D TARGET_D3D12; a pass that must not vote (SHaRC's
// training paths) also -D RTXPT_SKIP_NEEAT_FEEDBACK=1 [NV: Config.h:53-60]. At the first surfaces the picks are compiled in, one
// build for each pair in rt_neeat_host.hpp NEEAT_PICKS, by RTXPT's own names: -D RTXPT_NEE_TOTAL_CANDIDATE_SAMPLE_COUNT=<torches
// looked at for a ray> -D RTXPT_NEE_FULL_SAMPLE_COUNT=<shadow rays a surface> [NV: Sample.cpp:1320-1326 "It helps performance a
// lot when these are baked in"]. Without them (the paths, whose builds are many) they are the request's, RTXPT's other form [NV:
// PathTracerNEE.hlsli:289-293, :322-328 PtConsts.NEECandidateSamples, NEEFullSamples].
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
// Every surface of a path adds its vote to what the pixel's earlier ones left (NVIDIA's FeedbackReservoir::Add reads the sum and writes it
// back). Where the paths are sorted (PATH_REORDER) the thread may move in between, and then it sees its own write only when the picture is
// reordercoherent and NEEAT_VOTE_KEPT stands between the write and the next sort [OFFICIAL: hlsl-specs 0027 "Memory coherence and visibility"]. RTXPT
// leaves both out: a vote gets lost there, never light.
#if defined(PATH_REORDER)
#define NEEAT_VOTES reordercoherent
#define NEEAT_VOTE_KEPT Barrier(UAV_MEMORY, REORDER_SCOPE)
#else
#define NEEAT_VOTES
#define NEEAT_VOTE_KEPT
#endif
NEEAT_VOTES RWTexture2D<float> neeat_vote_weight : register(u0, space2);
NEEAT_VOTES RWTexture2D<uint> neeat_vote_light : register(u1, space2);
// The firefly filter's threshold of this pass, 0: no filter. SHaRC's training paths have their own in every DLSS mode: strength
// 0.50, and 1 ray compiled in [NV: SharcIntegration.h:56-58, SharcIntegration.cpp:355, :390-394].
#if defined(SHARC_UPDATE) && SHARC_UPDATE
static const float neeat_firefly = neeat_firefly_training;
#else
static const float neeat_firefly = neeat_firefly_threshold;
#endif

#if defined(RTXPT_NEE_TOTAL_CANDIDATE_SAMPLE_COUNT)
static const uint NEEAT_CANDIDATES = RTXPT_NEE_TOTAL_CANDIDATE_SAMPLE_COUNT;
#else
static const uint NEEAT_CANDIDATES = (lights_in_bounce >> LIGHTS_NEEAT_CANDIDATES_SHIFT) & 7u;
#endif
#if defined(RTXPT_NEE_FULL_SAMPLE_COUNT)
static const uint NEEAT_RAYS = RTXPT_NEE_FULL_SAMPLE_COUNT;
#else
static const uint NEEAT_RAYS = (lights_in_bounce >> LIGHTS_NEEAT_RAYS_SHIFT) & 3u;
#endif
// The tile list's part of the candidates, by RTXPT's default share [NV: SampleUI.h:213]. It compiles that in too, whether or
// not last frame has votes [NV: Sample.cpp:1322-1325], so not from the control buffer, whose share is 0 without votes.
static const uint NEEAT_TILE_CANDIDATES = NEEAT::ComputeCandidateSampleLocalCount(0.65f, NEEAT_CANDIDATES);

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
  float share;         // the kept candidate's part of all candidates' weights
  float3 light_point;  // the light's point its weight was taken from: its ray goes there
  float point_chance;  // that point's, over the solid angle (rt_light_point.hlsli LightPoint)
#if defined(NEEAT_LIGHT_TREE)
  float set_count;     // from the light tree: the candidates of the set it came from
#endif
};

// One torch for one ray [NV: PTN:80-160 GenerateLightSample, the counts :467-477 of LightSampler.hlsli]. `surface` has
// float3 LightAt(uint light, float2 random, out float3 light_point, out float point_chance): what the light gives it unshadowed
// from a point of it that `random` picks, 0 for a light that must not be picked. Every candidate has a point of its own and is
// weighed by the light from there [NV: PTN:102-141].
// A candidate's weight is that light's brightest channel. The game's light has its material in it, so this is RTXPT's exact
// weight (PTN:43-45); the one it ships switched on, light x the surface's chance to scatter that way (PTN:47), stands in for
// it to save time. The game's light shaders have no such chance to ask for; at a path hit (LightArriving) the two are the same.
// Where the includer defines NEEAT_LIGHT_TREE and it holds (tests), every candidate comes from NVIDIA's light tree instead
// (rt_light_tree.hlsli, defined before this file; `surface` then has its place from the eye in `position` and the face's own normal,
// turned to the ray, in `normal`): NEEAT_CANDIDATES from the tree of the last cut and one from the tree of the torches that came
// since. These are two sets that share no torch, so each candidate is weighed over the count of its own set alone [NV: RTXDI-Library
// Include/Rtxdi/DI/InitialSampling.hlsli:592-646; RTXDI FullSample LightingPasses.cpp:102-105 a second set gets one at a path's hits].
// A walk that ends without a torch is a candidate of weight 0: it stays in its set's count.
template <typename Surface>
NeeatPick NeeatPickLight(LightSampler light_sampler, Surface surface, inout RTXDI_RandomSamplerState rng) {
  NeeatPick pick;
  pick.light = NEEAT_INVALID_LIGHT_INDEX;
  pick.arriving = 0.f;
  pick.chance = 0.f;
  pick.from_tile = false;
  pick.share = 0.f;
  pick.light_point = 0.f;
  pick.point_chance = 1.f;
#if defined(NEEAT_LIGHT_TREE)
  pick.set_count = 1.f;
  const uint all_candidates = NEEAT_LIGHT_TREE ? (NEEAT_CANDIDATES + 1u) : NEEAT_CANDIDATES;
#define NEEAT_ALL_CANDIDATES all_candidates
#else  // the constant itself: a variable gives the same code in another order
#define NEEAT_ALL_CANDIDATES NEEAT_CANDIDATES
#endif
  if (light_sampler.IsEmpty()) return pick;
  const uint tile_candidates = light_sampler.IsScreenSpaceCoherent ? NEEAT_TILE_CANDIDATES : 0u;
  float all_weights = 0.f;
  float kept_weight = 0.f;
  for (uint candidate = 0u; candidate < NEEAT_ALL_CANDIDATES; ++candidate) {
    bool from_tile = candidate >= NEEAT_CANDIDATES - tile_candidates;
    uint light;
    float chance;
#if defined(NEEAT_LIGHT_TREE)
    const bool of_newcomers = candidate == NEEAT_CANDIDATES;  // the light tree's last one
    const float set_count = of_newcomers ? 1.f : (float)NEEAT_CANDIDATES;
    if (NEEAT_LIGHT_TREE) {
      from_tile = false;
      light = LightTreePick(of_newcomers ? LIGHT_TREE_NEW_ROOT : 0u, surface.position, surface.normal, NeeatRandom(rng), chance);
    } else
#endif
    if (from_tile) {
      light = light_sampler.SampleLocal(NeeatRandom(rng), chance);
    } else {
      light = light_sampler.SampleGlobal(NeeatRandom(rng), chance);
    }
    const float2 random_point = float2(NeeatRandom(rng), NeeatRandom(rng));
#if defined(NEEAT_LIGHT_TREE)
    if (NEEAT_LIGHT_TREE && light == NO_TREE_LIGHT) continue;  // its chance is 0
#endif
    float3 light_point;
    float point_chance;
    const float3 arriving = surface.LightAt(light, random_point, light_point, point_chance);
    float weight = max(arriving.r, max(arriving.g, arriving.b)) / chance;
#if defined(NEEAT_LIGHT_TREE)
    if (NEEAT_LIGHT_TREE) weight /= set_count;
#endif
    if (!(weight > 0.f)) continue;
    all_weights += weight;
    if (NeeatRandom(rng) * all_weights >= weight) continue;
    kept_weight = weight;
    pick.light = light;
    pick.arriving = arriving;
    pick.chance = chance;
    pick.from_tile = from_tile;
    pick.light_point = light_point;
    pick.point_chance = point_chance;
#if defined(NEEAT_LIGHT_TREE)
    pick.set_count = set_count;
#endif
  }
  if (kept_weight > 0.f) pick.share = kept_weight / all_weights;
  return pick;
}

// The surface's place in its path. At the first surface with the game's light (DiLight): 1, 1, 1.
struct NeeatPath {
  float3 reflected;   // the part of LightAt's light the surface sends on: the hit's albedo where LightAt has no material in it
  float throughput;   // the path's before this surface, the mean of its channels
  float firefly_k;    // the path's so far [NV: PathTracerHandleHit.hlsli:153 at each bounce, PathTracer.hlsli:78 1 at its start]
};

// What a pick whose ray found it visible adds to the surface is pick.arriving x path.reflected x this: one over the two lists'
// chances, for one of the surface's rays (a number, so that a caller can weigh matte and shine apart) [NV: PTN:216-247, the two lists weighed 1 : 1 (balance heuristic), each over its own
// candidates; RTXPT works it out after the ray too]. The weight against the surface's own rays (PTN:229-236) is 1: no ray can
// hit a torch (LightSampleableByBSDF false). Votes with that light x path.throughput for next frame [NV: PTN:263-281], then
// RTXPT's firefly filter caps what is returned, never the vote [NV: PTN:249-260, its own functions].
// A pick from the light tree has one chance alone, the tree's: no balance, and no vote for lists it was not in.
float NeeatWeight(LightSampler light_sampler, NeeatPick pick, NeeatPath path, inout RTXDI_RandomSamplerState rng) {
  const uint tile_candidates = light_sampler.IsScreenSpaceCoherent ? NEEAT_TILE_CANDIDATES : 0u;
  LightSample light_sample = LightSample::make();
  light_sample.LightIndex = pick.light;
  light_sample.SelectionPdf = pick.chance;
  light_sample.FromLocalDistribution = pick.from_tile;
  float own_chance;
  float other_chance;
  float own_count;
  float other_count;
  float balance;
#if defined(NEEAT_LIGHT_TREE)
  const bool from_tree = NEEAT_LIGHT_TREE;
  if (from_tree) {
    own_chance = pick.chance;
    other_chance = 0.f;
    own_count = pick.set_count;
    balance = 1.f;
  } else
#else
  const bool from_tree = false;
#endif
  {
    light_sampler.ComputeLightSelectionPdfs(light_sample, tile_candidates, NEEAT_CANDIDATES - tile_candidates, own_chance, other_chance, own_count, other_count);
    balance = EvalMIS(RTXPT_NEE_MIS_HEURISTIC, 1.f, own_chance, 1.f, other_chance);
  }
  const float weight = balance / (own_count * own_chance * pick.share * (float)NEEAT_RAYS);
  const float3 light = pick.arriving * path.reflected * weight;
  if (!from_tree && light_sampler.IsTemporalFeedbackRequired()) {
    light_sampler.InsertFeedbackFromNEE(pick.light, pick.from_tile ? other_chance : own_chance, NeeatNvidiaLuminance(light) * path.throughput, NeeatRandom(rng));
    NEEAT_VOTE_KEPT;
  }
  if (neeat_firefly == 0.f) return weight;
  const float firefly_k = ComputeNewScatterFireflyFilterK((lpfloat)path.firefly_k, pick.chance * pick.point_chance, 1.f);
  return weight * FireflyFilterShort(Average(light), neeat_firefly, firefly_k);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NEEAT_HLSLI_
