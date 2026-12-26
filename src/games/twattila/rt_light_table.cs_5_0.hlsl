/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Makes the place table (rt_light_table.h: what it is, its layout) from the frame's list of torches, in five passes a frame:
// how many entries each bucket gets, their running sums inside blocks of 256 buckets, the sums of the blocks, both added, and
// each torch to its places by an atomic subtraction from the bucket's end [NV: vk_gltf_renderer ec55fd4
// shaders/caustics_grid.slang, src/caustics.cpp:395-408; a torch in every cell it touches: GPU Gems 3 ch. 32, 32.1.2].
#include "./rt_light_match.h"
#include "./rt_light_table.h"

cbuffer rt_light_table_pass : register(b0) {
  uint phase;        // RT_LIGHT_TABLE_COUNT to RT_LIGHT_TABLE_SCATTER
  uint torch_count;  // of this frame's list
};
ByteAddressBuffer listed_torches : register(t0);  // RT_LIGHT_TABLE_LISTED_BYTES each
RWByteAddressBuffer light_table : register(u0);
RWByteAddressBuffer work : register(u1);  // all 0 before the first pass

groupshared uint sums[RT_LIGHT_TABLE_BLOCK];

// The running sum of `value` over the group's threads, each thread's own in it.
uint RunningSum(uint thread, uint value) {
  sums[thread] = value;
  GroupMemoryBarrierWithGroupSync();
  [unroll]
  for (uint distance_before = 1u; distance_before < RT_LIGHT_TABLE_BLOCK; distance_before *= 2u) {
    const uint before = (thread >= distance_before) ? sums[thread - distance_before] : 0u;
    GroupMemoryBarrierWithGroupSync();
    sums[thread] += before;
    GroupMemoryBarrierWithGroupSync();
  }
  return sums[thread];
}

[numthreads(RT_LIGHT_TABLE_BLOCK, 1, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
  const uint bucket_word = RT_LIGHT_TABLE_HEADER_BYTES + (id.x * 4u);
  const uint block_word = (RT_LIGHT_TABLE_BUCKETS + group.x) * 4u;
  [branch]
  if (phase == RT_LIGHT_TABLE_BLOCKS) {
    const uint held = min(work.Load(id.x * 4u), RT_LIGHT_TABLE_COUNT_MAX);
    light_table.Store(bucket_word, held);
    const uint sum = RunningSum(thread, held);
    work.Store(id.x * 4u, sum);
    if (thread == RT_LIGHT_TABLE_BLOCK - 1u) {
      work.Store(block_word, sum);
    }
  } else if (phase == RT_LIGHT_TABLE_SUMS) {
    const uint own_word = (RT_LIGHT_TABLE_BUCKETS + thread) * 4u;
    const uint block_sum = work.Load(own_word);
    work.Store(own_word, RunningSum(thread, block_sum) - block_sum);  // now where the block starts
    if (thread == 0u) {
      light_table.Store4(0u, uint4(RT_LIGHT_TABLE_TORCHES_BYTE, torch_count, 0u, 0u));
    }
  } else if (phase == RT_LIGHT_TABLE_ADD) {
    const uint end = work.Load(id.x * 4u) + work.Load(block_word);
    const uint held = light_table.Load(bucket_word);
    work.Store(id.x * 4u, end);
    light_table.Store(bucket_word, (held != 0u) ? ((end - held) | (held << RT_LIGHT_TABLE_COUNT_SHIFT)) : 0u);
  } else if (id.x < torch_count) {
    const uint4 torch = listed_torches.Load4(id.x * RT_LIGHT_TABLE_LISTED_BYTES);
    if (phase == RT_LIGHT_TABLE_COUNT) {
      light_table.Store4(RT_LIGHT_TABLE_TORCHES_BYTE + (id.x * 16u), torch);
    }
    // One that is no place at all matches no draw; farther out a float has no centimetres left. By the bits: the compiler may take
    // a test for no number away.
    if (all((torch & 0x7FFFFFFFu) < asuint(1.e5f))) {
      const int3 low = int3(floor(asfloat(torch.xyz) - RT_LIGHT_MATCH_DISTANCE));
      const int3 high = int3(floor(asfloat(torch.xyz) + RT_LIGHT_MATCH_DISTANCE));
      [loop]
      for (uint corner = 0u; corner < 8u; ++corner) {
        const bool3 upper = (uint3(corner, corner >> 1, corner >> 2) & 1u) != 0u;
        if (any(upper && low == high)) continue;  // an axis on which both sides lie in one cell counts once
        const int3 cell = upper ? high : low;
        const uint bucket = RtLightTableBucket(uint(cell.x), uint(cell.y), uint(cell.z));
        uint before;
        if (phase == RT_LIGHT_TABLE_COUNT) {
          work.InterlockedAdd(bucket * 4u, 1u, before);
        } else {
          work.InterlockedAdd(bucket * 4u, 0xFFFFFFFFu, before);
          // Past RT_LIGHT_TABLE_COUNT_MAX in one bucket the place runs below its first entry, and below 0: compared with its sign.
          const int slot = int(before) - 1;
          const int first = int(light_table.Load(RT_LIGHT_TABLE_HEADER_BYTES + (bucket * 4u)) & RT_LIGHT_TABLE_FIRST_MASK);
          if (slot >= first) {
            light_table.Store(RT_LIGHT_TABLE_ENTRIES_BYTE + (uint(slot) * 4u), id.x);
          }
        }
      }
    }
  }
}
