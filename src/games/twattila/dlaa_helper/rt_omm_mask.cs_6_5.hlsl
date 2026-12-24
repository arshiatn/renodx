/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The OMM SDK's CPU baker's masks (rt_d3d12.hpp ReadMasks; GPU Micromap Baking reads the textures themselves): the tested channel of a
// mask's mip 0 as floats, a row after the other: the value the rays' alpha test gets, not rounded to a byte (blocks' values lie between
// two bytes, sRGB's are finer near 0) [NV: OMM SDK integration_guide.md "Texture Compression (CPU, 4-state)"]. A thread a texel.
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_omm_mask.h -Vn RT_OMM_MASK.
#include "./rt_hit_textures.hlsli"

RWByteAddressBuffer target : register(u6);

cbuffer Dispatch : register(b1) {
  uint mask_id;
  uint channel;
  uint width;
  uint height;
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= width || id.y >= height) return;
  const Texture2D<float4> view = hit_texture_views[hit_texture_table[mask_id].descriptor];
  target.Store(((id.y * width) + id.x) * 4u, asuint(view.Load(int3(id.xy, 0))[channel]));
}
