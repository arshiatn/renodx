/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The smallest and the largest value of a mask's tested channel at mip 0, which the rays read: a solid cut-out whose mask is kept
// everywhere needs no alpha test (rt_d3d12.hpp JudgeMasks) [NV: Falcor TextureAnalyzer.cs.slang:70-160, one channel of it].
// A thread a texel.
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_mask_range.h -Vn RT_MASK_RANGE.
#include "./rt_hit_textures.hlsli"

// The smallest value's bits inverted, then the largest one's: a new buffer's zeros are below any value of either.
RWByteAddressBuffer range : register(u6);

cbuffer Dispatch : register(b1) {
  uint mask_id;
  uint channel;
  uint width;
  uint height;
};

static const float FLT_MAX = 3.402823466e+38f;

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  float smallest = FLT_MAX;
  float largest = 0.f;
  const bool inside = id.x < width && id.y < height;
  if (inside) {
    const Texture2D<float4> view = hit_texture_views[hit_texture_table[mask_id].descriptor];
    smallest = max(view.Load(int3(id.xy, 0))[channel], 0.f);
    largest = smallest;
  }
  if (WaveActiveAllTrue(!inside)) return;
  smallest = WaveActiveMin(smallest);
  largest = WaveActiveMax(largest);
  if (WaveIsFirstLane()) {
    range.InterlockedMax(0u, ~asuint(smallest));
    range.InterlockedMax(4u, asuint(largest));
  }
}
