/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Fewer paths than pixels under Ray Reconstruction (R-2550): which pixels a frame traces, by NVIDIA's pattern [NV: RTXPT 303b408,
// 1.9.0, Rtxpt\Shaders\Misc\SubSampling.h:143-161, compiled unmodified from a local copy (NVIDIA RTX SDKs License; not part of this
// file)], with RTXPT's own settings: Sobol numbers in blocks of 8 x 8 pixels [NV: SampleUI.h:232-233]. This software contains source
// code provided by NVIDIA Corporation.
// Before it: `frame`, `bounce_width`, `bounce_height` and `sub_sampling` (rt_scene.hlsli, rt_camera.hlsli).
// Build: -I <RTXPT>\Rtxpt\Shaders.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SUB_SAMPLING_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SUB_SAMPLING_HLSLI_

// What SubSampling.h names of RTXPT's constants and of its list pattern, which nothing here reads.
struct SubSamplingNoPathConstants {
  uint sampleBaseIndex;
};
struct SubSamplingNoConstants {
  SubSamplingNoPathConstants ptConsts;
};
struct SubSamplingNoMiniConstants {
  uint4 params;
};
static const SubSamplingNoConstants g_Const = (SubSamplingNoConstants)0;
static const SubSamplingNoMiniConstants g_MiniConst = (SubSamplingNoMiniConstants)0;
ByteAddressBuffer u_SubSamplingPixelList;
#include "Misc/SubSampling.h"
#pragma pack_matrix(column_major)  // the includer's own matrices, as rt_neeat.hlsli

static const uint SUB_SAMPLING_BLOCK = 8u;
static const uint SUB_SAMPLING_BLOCK_PIXELS = SUB_SAMPLING_BLOCK * SUB_SAMPLING_BLOCK;

// `sub_sampling`: RTXPT's scale (x, y << 8) and how many of those x * y pixels trace (<< 16) [NV: SampleUI.h:166-168]; 0: every
// pixel does.
bool SubSampled() { return (sub_sampling & 0xFFFFFFu) != 0u; }
uint2 SubSamplingScale() { return uint2(sub_sampling & 0xFFu, (sub_sampling >> 8) & 0xFFu); }
uint SubSamplingTraced() { return (sub_sampling >> 16) & 0xFFu; }
// The frames after which the pattern starts over with new numbers.
uint SubSamplingCycle() { return SubSamplingScale().x * SubSamplingScale().y; }
// The threads the launch has for a block, one line of them.
uint SubSamplingThreads() { return SUB_SAMPLING_BLOCK_PIXELS * SubSamplingTraced() / SubSamplingCycle(); }

// [NV: Sample.cpp:2185, :2258.] A harness seed moves the pattern by whole cycles (else two seeds would share one).
uint SubSamplingFrame() {
#if defined(NOISE_SEED_TERM)
  return (frame + 4u * noise_seed) & 8191u;
#else
  return frame & 8191u;
#endif
}

// The pixel a thread of the launch traces; false: none, its pixel is outside the picture.
bool TracedPixel(uint2 thread, out uint2 pixel) {
  return SubSampling_ThreadToPixel(thread, SubSamplingScale(), SubSamplingTraced(), RTXPT_SUB_SAMPLING_PATTERN_SOBOL_BLOCK, SUB_SAMPLING_BLOCK,
                                   SubSamplingFrame(), uint2(bounce_width, bounce_height), pixel);
}

// The pixels of a block that no thread traces are the rest of its sequence. A thread answers for those at the places from its first
// one on, in steps of SubSamplingThreads(), below SUB_SAMPLING_BLOCK_PIXELS.
uint FirstUntracedPlace(uint2 thread) { return SubSamplingThreads() + thread.x % SubSamplingThreads(); }

// The pixel at such a place: NVIDIA's function at every pixel, where a thread's place in its block is the place in the sequence.
// False: outside the picture.
bool UntracedPixel(uint2 thread, uint place, out uint2 pixel) {
  const uint threads = SubSamplingThreads();
  const uint first = (SubSamplingFrame() % SubSamplingCycle()) * threads;
  const uint2 every_thread = uint2(thread.x / threads * SUB_SAMPLING_BLOCK_PIXELS + (first + place) % SUB_SAMPLING_BLOCK_PIXELS, thread.y);
  return SubSampling_ThreadToPixel(every_thread, SubSamplingScale(), SubSamplingCycle(), RTXPT_SUB_SAMPLING_PATTERN_SOBOL_BLOCK, SUB_SAMPLING_BLOCK,
                                   SubSamplingFrame(), uint2(bounce_width, bounce_height), pixel);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SUB_SAMPLING_HLSLI_
