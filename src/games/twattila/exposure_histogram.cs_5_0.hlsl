/*
 * Copyright (c) 2014-2021, NVIDIA CORPORATION. All rights reserved.
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The lit scene's histogram of log2 luminance, every pixel shared between its two nearest bins [NV: Donut shaders/passes/
// histogram_cs.hlsl; the range: exposure_histogram.hlsli]. u_histogram is cleared before (scene_exposure.hpp).
#include "./exposure_histogram.hlsli"
#include "./render_scale.hlsli"

Texture2D<float4> t_scene : register(t0);
RWBuffer<uint> u_histogram : register(u0);

groupshared uint group_histogram[HISTOGRAM_BINS];

[numthreads(16, 16, 1)]
void main(uint index : SV_GroupIndex, uint2 pixel : SV_DispatchThreadID)
{
  // Donut's view rectangle: the part of the texture the 3D drew (all of it at 100% and where the upscaler's result stands in).
  uint2 size;
  t_scene.GetDimensions(size.x, size.y);
  size = uint2(round(float2(size) * FrameRenderShare()));

  if (index < HISTOGRAM_BINS) group_histogram[index] = 0u;
  GroupMemoryBarrierWithGroupSync();

  if (all(pixel < size)) {
    const float luminance = dot(t_scene[pixel].rgb, float3(0.2126f, 0.7152f, 0.0722f));
    const float bin = saturate((log2(max(luminance, 0.f)) - HISTOGRAM_MIN_LOG2) / HISTOGRAM_STOPS) * (HISTOGRAM_BINS - 1);
    const uint left = uint(floor(bin));
    const uint right_weight = uint(frac(bin) * HISTOGRAM_ONE);
    InterlockedAdd(group_histogram[left], HISTOGRAM_ONE - right_weight);
    if (right_weight != 0u) InterlockedAdd(group_histogram[left + 1u], right_weight);
  }
  GroupMemoryBarrierWithGroupSync();

  if (index < HISTOGRAM_BINS && group_histogram[index] != 0u) InterlockedAdd(u_histogram[index], group_histogram[index]);
}
