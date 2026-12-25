/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// GPU Micromap Baking (rt_d3d12.hpp BakeMicromapsOnGpu), a triangle a thread. Before the OMM SDK's bake: a bake's UVs (a
// packed half UV a corner from `source`, its place bound) copied to `target` for the SDK's GPU baker. The bake goes through
// every texel a micro-triangle covers: garbage UVs (some of the game's captures carry them) made bakes run for seconds
// (the GPU resets of ATN's game, 2026-10-28 and debug30). A triangle with a coordinate not finite, or whose micro-triangle
// at the bake's finest level spans more than TEXELS_A_MICRO_TRIANGLE texels [NV: RTX Remix rtx_opacity_micromap_manager.cpp
// :820-863, :957, RtxOptions.md maxTexelTapsPerMicroTriangle 64; MIT], goes to COLLAPSED (no texels to go through), and so does one
// whose box holds more than its part of what one request may read (`texel_limit`; the box, not the area: the SDK's level
// follows the area [omm_common.hlsli GetDynamicSubdivisionLevel], its raster walks each micro-triangle's box
// [omm_rasterize_cs.hlsli], so a thin triangle across the mask is one micro-triangle and walks all of it). After the bake
// (`indices`): `source` the bake's UVs, `target` its micromap indices; a collapsed triangle's becomes unknown opaque (the
// rays' alpha test decides there), the others are counted in `kept_triangles` (rt_micromap_texels.hpp EnoughTrianglesKept). A triangle
// with a severed corner (RT_SEVERED_UV) goes to SEVERED and says so in KEPT_SEVERED: the bake was read from a cut man, not from the
// form's own UVs (rt_d3d12.hpp MicromapBake::cut).
// rt_micromap_texels.hpp has the same rule for the processor's bakes.
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_omm_uvs.h -Vn RT_OMM_UVS.

#include "./rt_corner_places.h"

ByteAddressBuffer source : register(t0);
RWByteAddressBuffer target : register(u6);
RWByteAddressBuffer kept_triangles : register(u7);  // one count, KEPT_SEVERED

cbuffer Dispatch : register(b1) {
  uint triangles;
  uint indices;
  uint level;        // the bake's finest subdivision level
  uint mask_size;    // width | height << 16
  uint texel_limit;  // of the whole triangle's box
};

static const float TEXELS_A_MICRO_TRIANGLE = 64.f;
static const uint COLLAPSED = 0xC200C200u;  // (-3, -3) as halves in every corner: a kept triangle of them has no area either
static const uint SEVERED = 0xC201C201u;  // as COLLAPSED, another number: the second run knows it
static const uint KEPT_SEVERED = 0x80000000u;  // rt_micromap_texels.hpp
static const uint UNKNOWN_OPAQUE = 0xFFFFFFFCu;  // D3D12's special micromap index -4

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= triangles) return;
  const uint3 packed = source.Load3(id.x * 12u);
  if (indices != 0u) {
    if (all(packed == SEVERED)) {
      target.Store(id.x * 4u, UNKNOWN_OPAQUE);
      kept_triangles.InterlockedOr(0u, KEPT_SEVERED);
    } else if (all(packed == COLLAPSED)) {
      target.Store(id.x * 4u, UNKNOWN_OPAQUE);
    } else {
      kept_triangles.InterlockedAdd(0u, 1u);
    }
    return;
  }
  if (id.x == 0u) kept_triangles.Store(0u, 0u);
  if (any(packed == RT_SEVERED_UV)) {
    target.Store3(id.x * 12u, SEVERED.xxx);
    return;
  }
  const float2 texels = float2(mask_size & 0xFFFFu, mask_size >> 16);
  const float2 first = float2(f16tof32(packed.x), f16tof32(packed.x >> 16));
  float2 low = first;
  float2 high = first;
  float2 whole_low = first;
  float2 whole_high = first;
  bool kept = true;
  [unroll]
  for (uint corner = 0; corner < 3u; ++corner) {
    const float2 uv = float2(f16tof32(packed[corner]), f16tof32(packed[corner] >> 16));
    // The largest half: a NaN fails the comparison too.
    kept = kept && all(abs(uv) <= 65504.f);
    // The triangle's first micro-triangle: the others have its size.
    precise const float2 place = first + (uv - first) / float(1u << level);
    low = min(low, place);
    high = max(high, place);
    whole_low = min(whole_low, uv);
    whole_high = max(whole_high, uv);
  }
  precise const float2 span = floor(high * texels + 0.501f) - floor(low * texels - 0.501f) + 1.f;
  precise const float2 whole = (whole_high - whole_low) * texels + 1.f;
  kept = kept && round(span.x * span.y) <= TEXELS_A_MICRO_TRIANGLE && whole.x * whole.y <= float(texel_limit);
  target.Store3(id.x * 12u, kept ? packed : COLLAPSED);
}
