/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The OMM SDK's CPU baker's masks (rt_d3d12.hpp ReadMasks; GPU Micromap Baking reads the textures themselves): the tested channel of a
// mask's mip 0 as bytes, a row after the other. A texture of blocks can not be copied to texels, so it is read. A thread four texels.
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_omm_mask.h -Vn RT_OMM_MASK.
#include "./rt_hit_textures.hlsli"

RWByteAddressBuffer target : register(u6);

cbuffer Dispatch : register(b1) {
  uint mask_id;
  uint channel;
  uint width;
  uint height;
  uint row_bytes;  // `width` up to a multiple of four
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint2 first = uint2(id.x * 4u, id.y);
  if (first.x >= width || first.y >= height) return;
  const Texture2D<float4> view = hit_texture_views[hit_texture_table[mask_id].descriptor];
  uint packed = 0u;
  [unroll]
  for (uint texel = 0u; texel < 4u; ++texel) {
    if (first.x + texel < width) packed |= uint(round(saturate(view.Load(int3(first.x + texel, first.y, 0))[channel]) * 255.f)) << (texel * 8u);
  }
  target.Store((first.y * row_bytes) + first.x, packed);
}
