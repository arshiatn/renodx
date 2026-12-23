/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// GPU Micromap Baking (rt_d3d12.hpp BakeMicromapsOnGpu), a triangle a thread. Before the OMM SDK's bake: a bake's UVs (a
// packed half UV a corner from `source`, its place bound) copied to `target` for the SDK's GPU baker. The bake goes through
// every texel a micro-triangle covers: garbage UVs (some of the game's captures carry them) made bakes run for seconds
// (the GPU resets of ATN's game, 2026-10-28 and debug30). A triangle goes to COLLAPSED (no texels to go through) when
// a coordinate is no finite half, when its micro-triangles cover more than MICRO_TEXELS each [NV: Remix leaves those out,
// RtxOptions.md:526, rtx_opacity_micromap_manager.cpp:820-864: the texels of the first one's box, half a texel around it], or
// when its box holds more than its part of what one request may read (`texel_limit`; the box, not the area: the SDK's level
// follows the area [omm_common.hlsli GetDynamicSubdivisionLevel], its raster walks each micro-triangle's box
// [omm_rasterize_cs.hlsli], so a thin triangle across the mask is one micro-triangle and walks all of it). After the bake
// (`indices`): `source` the bake's UVs, `target` its micromap indices; a collapsed triangle's becomes unknown opaque (the
// rays' alpha test decides there).
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_omm_uvs.h -Vn RT_OMM_UVS.

ByteAddressBuffer source : register(t0);
RWByteAddressBuffer target : register(u6);

cbuffer Dispatch : register(b1) {
  uint triangles;
  uint indices;
  uint mask_size;    // width | height << 16
  uint texel_limit;  // of the whole triangle's box
};

static const float LARGEST_HALF = 65504.f;
static const float MICRO_EDGE = 1.f / 256.f;  // rt_d3d12.hpp MICROMAP_LEVEL's
static const float MICRO_TEXELS = 64.f;
static const float HALF_TEXEL = 0.501f;  // Remix's epsilon in it
// (-3, -3) as halves at all three corners. A real triangle like it has no area, so no ray hits it.
static const uint COLLAPSED = 0xC200C200u;
static const uint UNKNOWN_OPAQUE = 0xFFFFFFFCu;  // D3D12's special micromap index -4

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= triangles) return;
  const uint3 packed = source.Load3(id.x * 12u);
  if (indices != 0u) {
    if (all(packed == COLLAPSED)) target.Store(id.x * 4u, UNKNOWN_OPAQUE);
    return;
  }
  float2 uv[3];
  bool kept = true;
  [unroll]
  for (uint corner = 0; corner < 3u; ++corner) {
    uv[corner] = float2(f16tof32(packed[corner]), f16tof32(packed[corner] >> 16));
    // A NaN fails the comparison too.
    kept = kept && all(abs(uv[corner]) <= LARGEST_HALF);
  }
  const float2 size = float2(mask_size & 0xFFFFu, mask_size >> 16);
  const float2 along = uv[1] - uv[0];
  const float2 across = uv[2] - uv[0];
  const float2 low = uv[0] + (MICRO_EDGE * min(0.f, min(along, across)));
  const float2 high = uv[0] + (MICRO_EDGE * max(0.f, max(along, across)));
  const float2 box = floor((high * size) + HALF_TEXEL) - floor((low * size) - HALF_TEXEL) + 1.f;
  const float2 reach = ((max(0.f, max(along, across)) - min(0.f, min(along, across))) * size) + 1.f;
  kept = kept && box.x * box.y <= MICRO_TEXELS && reach.x * reach.y <= float(texel_limit);
  target.Store3(id.x * 12u, kept ? packed : COLLAPSED);
}
