/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Water Caustics, step 2 b: the footprints of level `light_level` whose light a pixel of the bed reads this frame, in a list, and their count
// [NV: Ray Tracing Gems II 30.3: the valid hit points are counted, and only they are drawn]. Read: the tiles water_light_marks.cs marked
// [REF: Olsson et al. 2014, "Efficient Virtual Shadow Maps for Many Lights": the pages the picture needs, marked by its pixels]. A point without
// water lands as level water, so it counts too. 8 slices x 512 x 512 points at most.
#include "./water_light_quad.hlsli"

Texture2DArray<uint> marks : register(t1);
RWByteAddressBuffer draw_arguments : register(u0);
RWByteAddressBuffer footprints : register(u1);  // a uint each: the point's x, its y << 9, the slice << 18

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const int2 at = int2(id.xy);
  const float2 bend = bend_map.Load(int4(at, light_level, 0)).xy;
  const float4 landed_change = LandedChange(at);
  uint kept[WATER_LIGHT_SLICES];
  uint count = 0u;
  [loop] for (uint slice = 0u; slice < WATER_LIGHT_SLICES; ++slice) {
    const Quad quad = QuadOf(at, bend, landed_change, slice);
    const float2 reach = abs(quad.across) + abs(quad.along);
    const int2 low = int2(max(floor((quad.middle - reach) / float(WATER_LIGHT_TILE)), 0.f));
    const int2 high = int2(min(floor((quad.middle + reach) / float(WATER_LIGHT_TILE)), float(WATER_LIGHT_TILES) - 1.f));
    uint read = 0u;
    [loop] for (int y = low.y; y <= high.y; ++y) {
      [loop] for (int x = low.x; x <= high.x; ++x) read |= marks.Load(int4(x, y, light_level * WATER_LIGHT_SLICES + slice, 0));
    }
    kept[slice] = 0u;
    if (read != 0u) kept[count++] = id.x | (id.y << 9u) | (slice << 18u);
  }
  if (count == 0u) return;
  uint first;
  draw_arguments.InterlockedAdd(16u * light_level, 6u * count, first);
  [loop] for (uint index = 0u; index < count; ++index) footprints.Store(4u * (first / 6u + index), kept[index]);
}
