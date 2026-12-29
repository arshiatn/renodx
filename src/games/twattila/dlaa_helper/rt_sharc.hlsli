/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's SHaRC radiance cache (SHaRC Radiance Cache), compiled with NVIDIA's SHaRC 1.8.3 headers
// (NVIDIA RTX SDKs License; build.ps1 fetches them into build\downloads\sharc at build time: not part of this file; the
// helper's notices, credits.hpp, carry NVIDIA's sentence). A world hash grid of the light leaving surfaces (voxels
// sharc_scene_scale's size, below), filled by sparse paths (rt_sharc_update.hlsl), merged with the frames before it
// (rt_sharc_resolve.hlsl) and read where a path of the Light Bounce or a reflection's meets a surface (rt_sharc_path.hlsli) in
// place of the helper's own cache. Its buffers sit at u6-u8 (root descriptors). A voxel holds RTX Remix's light: only what came
// by later bounces, each hit's own light made fresh at a read [NV: dxvk-remix sharc_integrator_utilities.slangh:231-232,
// :300-311] (SHARC_WHOLE_LIGHT: all of it).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_HLSLI_

// 2^22 entries: SHaRC's "solid baseline" [NV: SHARC docs\Integration.md:26, AGENTS.md:308] (R-1824 #50, ATN's R-1826):
// 160 MiB of buffers (keys 32, sums 64, resolved 64), 80 MiB more than 2^21. CONTROL_SHARC_ENTRIES_21 (tests only): 2^21,
// the size before. rt_d3d12.hpp SHARC_ENTRIES.
#if defined(CONTROL_SHARC_ENTRIES_21)
static const uint SHARC_CAPACITY = 1u << 21;
#else
static const uint SHARC_CAPACITY = 1u << 22;
#endif
RWStructuredBuffer<uint64_t> sharc_keys : register(u6);
// Its indices stay within the buffers (root descriptors: no bounds checks): a key's 16 slots start at most at
// SHARC_CAPACITY - 16 [NV: SHARC include\HashGridCommon.h:137-142], the resolve's search ends at the capacity
// [NV: include\SharcCommon.h:902].
#if defined(CONTROL_SHARC_INDEX_LIMIT)
// Tests only: every index held within the buffers, and each one from CONTROL_SHARC_INDEX_LIMIT on counted in the last key.
uint SharcCountedIndex(uint index) {
  if (index >= CONTROL_SHARC_INDEX_LIMIT) InterlockedAdd(sharc_keys[SHARC_CAPACITY - 1u], uint64_t(1));
  return min(index, SHARC_CAPACITY - 1u);
}
#define BUFFER_AT_OFFSET(name, offset) name[SharcCountedIndex(offset)]
#endif
#if defined(CONTROL_SHARC_COUNTS)
// Tests only: the keys before the last one count, out of the resolve's reach: samples handed to a voxel with light, those held
// back by sharc_too_bright, the largest sum one channel of a voxel had in one frame, the samples of that frame's fullest voxel.
static const uint SHARC_COUNTS = SHARC_CAPACITY - 5u;
#endif
#define HASH_GRID_ENABLE_64_BIT_ATOMICS 1
// A hit's glow and its colour's share of the voxel go in apart, as in RTXPT [NV: RTXPT Rtxpt\Sharc\SharcIntegration.h:37-38]
// (MakeSharcHit): no hit has a glow (0) or a material (1) before the hits' materials are known.
#define SHARC_SEPARATE_EMISSIVE 1
#define SHARC_MATERIAL_DEMODULATION 1
// SHARC_ENABLE_SH_ENCODING stays 0, as in RTX Remix [NV: sharc.slangh:39]: the cache's hits are matte (rt_material_slot.hlsli), a
// voxel's light has no view.
#include "SharcCommon.h"
#include "./rt_sharc_bits.h"
// Depth 4 with the cache reading itself hung the GPU (the 5090, R-1631).
#if SHARC_UPDATE && SHARC_PROPAGATION_DEPTH > 3
#error SHARC_PROPAGATION_DEPTH is at most 3
#endif

static const float SHARC_RAY_LENGTH = 1e6f;  // metres: the update's rays and the readers' later ones end nowhere

RWStructuredBuffer<SharcAccumulationData> sharc_accumulated : register(u7);
RWStructuredBuffer<SharcPackedData> sharc_resolved : register(u8);

// A voxel's size: 2^L / sharc_scene_scale m, L = clamp(floor(log2 d), 1, 511) at d m from the camera (base 2, level
// bias 0) [NV: SHARC include\HashGridCommon.h:144-159], so between d / 2s and d / s from 2 m on (2 / s below: level 1):
// at 10 m 0.23 m (s 35), 0.20 m (s 40), 0.16 m (s 50, the default: RTX Remix's and the guide's). A runtime constant as RTXPT's [NV: RTXPT
// Rtxpt\Sharc\SharcIntegration.cpp:133, :262; SHaRC's tunables are "configurable", SHARC AGENTS.md:305-317]:
// rt_camera.hlsli sharc_scene_scale, Radiance Cache Detail 50 (dlaa_bridge.h RT_SHARC_SCENE_SCALE) / 40 / 35 (RTXPT's).
// SHaRC asks debug validation before a hard-coded scale (AGENTS.md:317): V35 passes before 35 ships to players.
#if defined(CONTROL_SHARC_SCALE_40) || defined(CONTROL_SHARC_SCALE_50) || defined(LAB_SHARC_SCALE_35)
#error The SHaRC scale arms are gone: the scale is a runtime constant (Radiance Cache Detail, RENODX_TW_SHARC_SCENE_SCALE)
#endif

SharcParameters Sharc() {
  SharcParameters parameters;
  parameters.hashGridParameters.cameraPosition = GlobalPlace(Camera());  // the voxels' keys are global places
  parameters.hashGridParameters.logarithmBase = SHARC_GRID_LOGARITHM_BASE;
  parameters.hashGridParameters.sceneScale = sharc_scene_scale;
  parameters.hashGridParameters.levelBias = SHARC_GRID_LEVEL_BIAS;
  parameters.hashGridData.capacity = SHARC_CAPACITY;
  parameters.hashGridData.hashEntriesBuffer = sharc_keys;
  parameters.radianceScale = sharc_radiance_scale;
  parameters.accumulationBuffer = sharc_accumulated;
  parameters.resolvedBuffer = sharc_resolved;
  return parameters;
}

// A surface as the update stores it and the paths ask for it: by its triangle's normal turned toward the ray (a leaf, by its record's flags
// `record_flags` as SurfaceTransmittance's: SHARC_LEAVES_ONE_CELL), `emissive`
// its glow (never kept in the voxel), `demodulation` the colour factor taken out of the voxel's light and put back at a read.
SharcHitData MakeSharcHit(float3 position, float3 face_normal, uint record_flags, float3 emissive, float3 demodulation) {
  SharcHitData hit;
  hit.positionWorld = GlobalPlace(position);
  const bool leaf = (record_flags & (RECORD_MASKED | RECORD_GRASS)) == RECORD_MASKED;
  hit.normalWorld = (leaf && (sharc_flags & SHARC_LEAVES_ONE_CELL) != 0u) ? float3(0.f, 0.f, 1.f) : face_normal;
  hit.materialDemodulation = demodulation;
  hit.emissive = emissive;
#if defined(CONTROL_SHARC_READ_FACTOR_2)
  hit.materialDemodulation *= CACHE_PATH ? 1.f : 2.f;  // tests only: the reader's factor is not the update's
#endif
  return hit;
}

// The factor taken out of a voxel's light at a surface of base colour `colour` and put back at a read: each channel's
// colour, at least 0.05, and the mean of a dim coat over it, F0 at least 0.02 [NV: RTXPT PathTracerSHaRC.hlsli:227-233]. The
// hits have no F0 before R-2386: 0. 1 without SHARC_DEMODULATED.
float3 SharcDemodulation(float3 colour) {
  if ((sharc_flags & SHARC_DEMODULATED) == 0u) return 1.f;
  return max(colour, 0.05f) + 0.02f / 21.f;
}

// Light handed to the update: NaN and negative channels as 0 (max takes the number; a NaN's uint conversion is undefined),
// infinite ones at FP16's most. A channel's sum a voxel a frame wraps at 2^32 / sharc_radiance_scale.
float3 SharcInput(float3 light) {
  return min(max(light, 0.f), 65504.f);
}

// A voxel's size at `position`: a ray shorter than its diagonal reads no cache (that light may be its own surface's;
// SHaRC 1.8.3's validSegmentLength).
float SharcVoxelSize(float3 position) {
  const HashGridParameters grid = Sharc().hashGridParameters;
  return HashGridGetVoxelSize(HashGridGetLevel(GlobalPlace(position), grid), grid);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_HLSLI_
