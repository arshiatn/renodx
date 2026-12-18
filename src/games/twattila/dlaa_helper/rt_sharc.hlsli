/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's SHaRC radiance cache (SHaRC Radiance Cache, Experimental), compiled with NVIDIA's SHaRC 1.8.3 headers
// (NVIDIA RTX SDKs License; build.ps1 fetches them into build\downloads\sharc at build time: not part of this file; the
// helper's notices, credits.hpp, carry NVIDIA's sentence). A world hash grid of the light leaving surfaces (voxels
// sharc_scene_scale's size, below), filled by sparse paths (rt_sharc_update.hlsl), merged with the frames before it
// (rt_sharc_resolve.hlsl) and read where a Light Bounce path meets a surface the screen does not know
// (rt_path.hlsli PathRadiance) in place of the helper's own cache (the reflections keep it: their SHaRC variant hung the
// GPU at 4K). Its buffers sit at u6-u8 (root descriptors).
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
// Every access of its buffers within them (root descriptors: no bounds checks).
#define BUFFER_AT_OFFSET(name, offset) name[min((offset), SHARC_CAPACITY - 1u)]
#define HASH_GRID_ENABLE_64_BIT_ATOMICS 1
#include "SharcCommon.h"

RWStructuredBuffer<uint64_t> sharc_keys : register(u6);
RWStructuredBuffer<SharcAccumulationData> sharc_accumulated : register(u7);
RWStructuredBuffer<SharcPackedData> sharc_resolved : register(u8);

// rt_camera.hlsli sharc_update_flags (rt_d3d12.hpp SHARC_UPDATE_*): the cell's texel on Remix's jittered lattice (else the
// guide's random texel of its block), the records counted (Remix Medium and High), no record where a path starts
// (RENODX_TW_SHARC_NO_START_RECORD, recorder builds: the A/B of NVIDIA's start record against today's form).
static const uint SHARC_UPDATE_LATTICE = 1u;
static const uint SHARC_UPDATE_COUNT = 2u;
static const uint SHARC_UPDATE_NO_START_RECORD = 4u;

#if SHARC_UPDATE
// The update's counters (u90; rt_d3d12.hpp reads them back for the update grid, sharc_grid_): [0] every record (each
// SharcUpdateHit), [1] the paths (counted at their primary vertex), one atomic a wave each, Remix's
// incrementUpdateCounters [RX: sharc_integrator_utilities.slangh:142-159, called at :307-311]. A uniform branch.
RWBuffer<uint> sharc_counts : register(u90);
void SharcCountRecord(bool primary_vertex) {
  if ((sharc_update_flags & SHARC_UPDATE_COUNT) == 0u) return;
  const uint records = WaveActiveCountBits(true);
  const uint paths = WaveActiveCountBits(primary_vertex);
  if (WaveIsFirstLane()) {
    InterlockedAdd(sharc_counts[0], records);
    if (paths > 0u) {
      InterlockedAdd(sharc_counts[1], paths);
    }
  }
}
#endif

// A voxel's size: 2^L / sharc_scene_scale m, L = clamp(floor(log2 d), 1, 511) at d m from the camera (base 2, level
// bias 0) [NV: SHARC include\HashGridCommon.h:144-159], so between d / 2s and d / s from 2 m on (2 / s below: level 1):
// at 10 m 0.23 m (s 35), 0.20 m (s 40), 0.16 m (s 50). A runtime constant as RTXPT's [NV: RTXPT
// Rtxpt\Sharc\SharcIntegration.cpp:133, :262; SHaRC's tunables are "configurable", SHARC AGENTS.md:305-317]:
// rt_camera.hlsli sharc_scene_scale, Radiance Cache Detail 35 (RTXPT's, dlaa_bridge.h RT_SHARC_SCENE_SCALE) / 40 / 50.
// SHaRC asks debug validation before a hard-coded scale (AGENTS.md:317): V35 passes before 35 ships to players.
#if defined(CONTROL_SHARC_SCALE_40) || defined(CONTROL_SHARC_SCALE_50) || defined(LAB_SHARC_SCALE_35)
#error The SHaRC scale arms are gone: the scale is a runtime constant (Radiance Cache Detail, RENODX_TW_SHARC_SCENE_SCALE)
#endif
static const float SHARC_RADIANCE_SCALE = 1000.f;
// A sample's largest luminance: the update's sums are uint32 at SHARC_RADIANCE_SCALE (4.29e6 a channel a voxel a frame),
// so a voxel holds over 4,000 such samples a frame before one wraps.
#if defined(CONTROL_SHARC_SAMPLE_MAX_4096)
// R-967's control (lab only): torch-lit surfaces under a 4x cap; a voxel then wraps past ~1,000 such samples a frame.
static const float SHARC_SAMPLE_MAX = 4096.f;
#else
static const float SHARC_SAMPLE_MAX = 1024.f;
#endif

SharcParameters Sharc() {
  SharcParameters parameters;
  parameters.hashGridParameters.cameraPosition = Camera();
  parameters.hashGridParameters.logarithmBase = SHARC_GRID_LOGARITHM_BASE;
  parameters.hashGridParameters.sceneScale = sharc_scene_scale;
  parameters.hashGridParameters.levelBias = SHARC_GRID_LEVEL_BIAS;
  parameters.hashGridData.capacity = SHARC_CAPACITY;
  parameters.hashGridData.hashEntriesBuffer = sharc_keys;
  parameters.radianceScale = SHARC_RADIANCE_SCALE;
  parameters.accumulationBuffer = sharc_accumulated;
  parameters.resolvedBuffer = sharc_resolved;
  return parameters;
}

// Light handed to the update: NaN and negative channels as 0 (max takes the number; a NaN's uint conversion is undefined),
// infinite ones at FP16's most, its luminance at most SHARC_SAMPLE_MAX (1.8.3 has no anti-firefly filter; 1.6.5's acted
// only on sample weights above 2, ours are at most 1).
float3 SharcInput(float3 light) {
  const float3 finite = min(max(light, 0.f), 65504.f);
  return finite * min(SHARC_SAMPLE_MAX / max(Luminance(finite), 1e-30f), 1.f);
}

// A voxel's size at `position`: a ray shorter than its diagonal reads no cache (that light may be its own surface's;
// SHaRC 1.8.3's validSegmentLength).
float SharcVoxelSize(float3 position) {
  const HashGridParameters grid = Sharc().hashGridParameters;
  return HashGridGetVoxelSize(HashGridGetLevel(position, grid), grid);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_HLSLI_
