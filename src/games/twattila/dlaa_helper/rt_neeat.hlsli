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
// lot when these are baked in"]. A build with both kinds of path (CACHE_PATH) gets none of these words, it
// asks at run time. Without them (the paths, whose builds are many) they are the request's, RTXPT's other form [NV:
// PathTracerNEE.hlsli:289-293, :322-328 PtConsts.NEECandidateSamples, NEEFullSamples]. The tiles' lists (rt_neeat_host.hpp
// NEEAT_LIST_SIZES) are the same two ways: -D NEEAT_QUALITY_PRESET=<0 to 2>, NVIDIA's own name, or the request's.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NEEAT_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NEEAT_HLSLI_

#if !defined(PATH_FIREFLY) || defined(PATH_NEEAT)  // the picks' (below): the filter alone draws no number
#include "Rtxdi/Utils/RandomSamplerState.hlsli"
#endif

// What LightSampler.hlsli needs from outside: STATIC_ASSERT (NVIDIA's own Config.h), its debug cross, and its Luminance
// under another name (rt_scene.hlsli has one).
#include "PathTracer/Config.h"
#if defined(__NEEAT_CONFIG_HLSL__)  // asked first: that file names NEEAT_QUALITY_PRESET itself (NEEATConfig.h:24-26)
#error NEEATConfig.h came before rt_neeat.hlsli: the tiles' lists would be Low's whatever the request says
#endif
#if !defined(NEEAT_QUALITY_PRESET)
#include "Libraries/NEE-AT/NEEATConfig.h"
// [OURS OP-571: the tile's side and its list's places from the request, in NVIDIA's own names, so that LightSampler.hlsli below stands as it
// is. RTXPT compiles its path tracer again at the player's setting (Sample.cpp:2041, :2787-2789); ours is compiled before, and a build a
// setting for every one that lights a hit would be 312 more. The numbers are the same (NEEATConfig.h:36-50). The search in a list ends by
// itself, so Ultra's 10 steps, a constant for its unrolled loop, find in 128 and 256 places what 8 and 9 do.]
static const uint NEEAT_LISTS = (lights_in_bounce >> LIGHTS_NEEAT_LISTS_SHIFT) & 3u;
#undef RTXPT_LIGHTING_SAMPLING_BUFFER_TILE_SIZE
#define RTXPT_LIGHTING_SAMPLING_BUFFER_TILE_SIZE (NEEAT_LISTS == 2u ? 6u : 8u)
#undef RTXPT_LIGHTING_LOCAL_PROXY_COUNT
#define RTXPT_LIGHTING_LOCAL_PROXY_COUNT (128u << NEEAT_LISTS)
#undef RTXPT_LIGHTING_LOCAL_PROXY_BINARY_SEARCH_STEPS
#define RTXPT_LIGHTING_LOCAL_PROXY_BINARY_SEARCH_STEPS (10)
#endif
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
#if SHARC_UPDATE && SHARC_QUERY
#define neeat_firefly (CACHE_PATH ? neeat_firefly_training : neeat_firefly_threshold)
#elif SHARC_UPDATE
static const float neeat_firefly = neeat_firefly_training;
#else
static const float neeat_firefly = neeat_firefly_threshold;
#endif

// What RTXPT's firefly filter leaves of a light a path meets, `light` before the path's throughput, at `path_k`, the path's part of the
// threshold there: the sky's (rt_path.hlsli EscapedSky, rt_sharc_update.hlsli), the sun's at a hit (HitSunLight). By the mean of its
// channels [NV: PathTracer.hlsli:312-316, PathTracerHandleHit.hlsli:345-352, its own function]. NeeatWeight cuts a torch's samples.
float FireflyShare(float3 light, float path_k) {
  return (neeat_firefly == 0.f) ? 1.f : FireflyFilterShort(Average(light), neeat_firefly, path_k);
}

// PATH_FIRES (rt_path.hlsli): this build's path hits know the burning meshes' triangles in the list; whether this frame has any.
#if defined(PATH_FIRES)
static const bool neeat_fires = (lights_in_bounce & LIGHTS_FIRES) != 0u;
static const bool neeat_fires_approximate = (lights_in_bounce & LIGHTS_FIRES_APPROXIMATE) != 0u;
#endif

// The rest is the picks': not in a build that picks its torches by the light grid (PATH_FIREFLY alone).
#if !defined(PATH_FIREFLY) || defined(PATH_NEEAT)
#if defined(RTXPT_NEE_TOTAL_CANDIDATE_SAMPLE_COUNT)
static const uint NEEAT_CANDIDATES = RTXPT_NEE_TOTAL_CANDIDATE_SAMPLE_COUNT;
#else
static const uint NEEAT_CANDIDATES = (lights_in_bounce >> LIGHTS_NEEAT_CANDIDATES_SHIFT) & 7u;
#endif
#if defined(RTXPT_NEE_FULL_SAMPLE_COUNT)
static const uint NEEAT_RAYS = RTXPT_NEE_FULL_SAMPLE_COUNT;
#elif SHARC_UPDATE && SHARC_QUERY
#define NEEAT_RAYS (CACHE_PATH ? 1u : ((lights_in_bounce >> LIGHTS_NEEAT_RAYS_SHIFT) & 3u))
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
#if defined(PATH_FIRES)
  float scatter_chance;  // the surface's own next ray's toward light_point, over the solid angle; 0: that ray can not bring this light. The caller's
#endif
};

// One torch for one ray [NV: PTN:80-160 GenerateLightSample, the counts :467-477 of LightSampler.hlsli]. `surface` has
// float3 LightAt(uint light, float2 random, out float3 light_point, out float point_chance): what the light gives it unshadowed
// from a point of it that `random` picks, 0 for a light that must not be picked. Every candidate has a point of its own and is
// weighed by the light from there [NV: PTN:102-141].
// A candidate's weight is that light's brightest channel. The game's light has its material in it, so this is RTXPT's exact
// weight (PTN:43-45); the one it ships switched on, light x the surface's chance to scatter that way (PTN:47), stands in for
// it to save time. The game's light shaders have no such chance to ask for; at a path hit (LightArriving) the two are the same.
// The place for a third list, for path hits off the screen (test arms, none written): a light tree (Falcor's LightBVHSampler
// with the game's own fall-off as its weight), then RTX Remix's light cache, then a grid of ours. Each needs what the two
// here have: a random light of its list for this surface, and the chance of any given light in it for the balance weight.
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
#if defined(PATH_FIRES)
  pick.scatter_chance = 0.f;
#endif
  if (light_sampler.IsEmpty()) return pick;
  const uint tile_candidates = light_sampler.IsScreenSpaceCoherent ? NEEAT_TILE_CANDIDATES : 0u;
  float all_weights = 0.f;
  float kept_weight = 0.f;
  for (uint candidate = 0u; candidate < NEEAT_CANDIDATES; ++candidate) {
    const bool from_tile = candidate >= NEEAT_CANDIDATES - tile_candidates;
    uint light;
    float chance;
    if (from_tile) {
      light = light_sampler.SampleLocal(NeeatRandom(rng), chance);
    } else {
      light = light_sampler.SampleGlobal(NeeatRandom(rng), chance);
    }
    const float2 random_point = float2(NeeatRandom(rng), NeeatRandom(rng));
#if defined(PATH_FIRES)
    // One of a cluster's triangles [NV: PTN:105-117; it draws this number in every frame, here only one with fires does, so that the others
    // keep their numbers].
    if (neeat_fires) LightCluster::MaybeUnwrap(neeat_lights, light, chance, NeeatRandom(rng));
#endif
    float3 light_point;
    float point_chance;
    const float3 arriving = surface.LightAt(light, random_point, light_point, point_chance);
    const float weight = max(arriving.r, max(arriving.g, arriving.b)) / chance;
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
// candidates; RTXPT works it out after the ray too]. The weight against the surface's own rays (PTN:229-236) is 1 for a torch: no ray can
// hit one (LightSampleableByBSDF false); a burning triangle's is NVIDIA's (rt_fire_hits.hlsli FireMet has the rays' side). Votes with that light x path.throughput for next frame [NV: PTN:263-281], then
// RTXPT's firefly filter caps what is returned, never the vote [NV: PTN:249-260, its own functions].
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
  light_sampler.ComputeLightSelectionPdfs(light_sample, tile_candidates, NEEAT_CANDIDATES - tile_candidates, own_chance, other_chance, own_count, other_count);
  const float balance = EvalMIS(RTXPT_NEE_MIS_HEURISTIC, 1.f, own_chance, 1.f, other_chance);
#if defined(PATH_FIRES)
  float weight = balance / (own_count * own_chance * pick.share * (float)NEEAT_RAYS);
  if (pick.scatter_chance > 0.f) {
    light_sample.SolidAnglePdf = pick.point_chance;
    light_sample.LightSampleableByBSDF = true;
    // [NV: PTN:229-236, both of its forms.] Its own check alone reads the surface's place.
    if (neeat_fires_approximate) {
      weight *= light_sampler.ComputeLightVsBSDF_MIS_ForLight_Approx(light_sample, NEEAT_CANDIDATES, NEEAT_RAYS, pick.scatter_chance);
    } else {
      weight *= light_sampler.ComputeLightVsBSDF_MIS_ForLight(0.f, light_sample, own_chance, other_chance, own_count, other_count, NEEAT_CANDIDATES, NEEAT_RAYS, pick.scatter_chance);
    }
  }
#else
  const float weight = balance / (own_count * own_chance * pick.share * (float)NEEAT_RAYS);
#endif
  const float3 light = pick.arriving * path.reflected * weight;
  if (!CACHE_PATH && light_sampler.IsTemporalFeedbackRequired()) {
    light_sampler.InsertFeedbackFromNEE(pick.light, pick.from_tile ? other_chance : own_chance, NeeatNvidiaLuminance(light) * path.throughput, NeeatRandom(rng));
    NEEAT_VOTE_KEPT;
  }
  if (neeat_firefly == 0.f) return weight;
  const float firefly_k = ComputeNewScatterFireflyFilterK((lpfloat)path.firefly_k, pick.chance * pick.point_chance, 1.f);
  return weight * FireflyFilterShort(Average(light), neeat_firefly, firefly_k);
}
#endif  // PATH_NEEAT

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NEEAT_HLSLI_
