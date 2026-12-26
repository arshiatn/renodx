/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What rt_di_gradient.hlsl leaves for rt_di_confidence.hlsl (after rt_scene.hlsli): blocks of 3 x 3 pixels of the last trace's picture.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_CONFIDENCE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_CONFIDENCE_HLSLI_

// [NV: RTXDI FullSample ShaderParameters.h:35-37 RTXDI_GRAD_FACTOR, RTXDI_GRAD_STORAGE_SCALE, RTXDI_GRAD_MAX_VALUE]
static const uint GRADIENT_BLOCK = 3u;  // rt_d3d12.hpp Di's grid too
static const float GRADIENT_SCALE = 256.f;
static const float GRADIENT_MOST = 65504.f;

// xy: how much the matte light and the shine of the block's torch pick changed, zw: the light that is held against, times GRADIENT_SCALE.
// Two, for the blur in turns.
RWTexture2D<float4> gradient[2] : register(u172);
// The surface that stands for the block: its place in this trace's space (as floats), then its normal, 14 bits an axis, and its pixel in
// the block, 0 to 8 from bit 28 on (NO_BLOCK_SURFACE: none).
RWTexture2D<uint4> block_surface : register(u176);
static const uint NO_BLOCK_SURFACE = 15u;

uint4 PackBlockSurface(float3 place, float3 normal, uint pixel) {
  const uint folded = OctahedralEncode(normal);
  return uint4(asuint(place), ((folded & 0xFFFFu) >> 2u) | ((folded >> 18u) << 14u) | (pixel << 28u));
}
float3 BlockNormal(uint4 packed) {
  return OctahedralDecode(((packed.w & 0x3FFFu) << 2u) | (((packed.w >> 14u) & 0x3FFFu) << 18u));
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_CONFIDENCE_HLSLI_
