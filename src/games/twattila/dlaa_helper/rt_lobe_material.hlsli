/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What NVIDIA's material needs at a reflection besides its Fresnel and its many bounces (../material_shine.hlsli
// MaterialShineFresnel, MaterialShineBounces): the G-buffer's F0, and the share the built-in filter divides out.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LOBE_MATERIAL_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LOBE_MATERIAL_HLSLI_

#include "../material_shine.hlsli"
#include "../rr_specular.hlsli"

// dlaa_bridge.h Shared::specular_f0: F0 to the power 1 / 2.2 in 8 bits.
float3 LobeF0(float3 coded) { return pow(coded, 2.2f); }

// The built-in filter's: divided out before its history, multiplied in after it [NV: dxvk-remix demodulate.comp.slang:49-53, :69-70,
// albedo brdf.slangh:703-713; the floor on both sides: RTXDI FullSample ShadingHelpers.hlsli:119-122, CompositingPass.hlsl:98-102].
// Remix's factor of roughness is left out, as in RTXDI. `normal`: the guide's own, on both sides (no pass bends it where this
// filter runs).
float3 FilterFactor(float3 f0, float alpha, float3 normal, float3 view) {
  return max(RrSpecularAlbedo(f0, sqrt(alpha), dot(normal, view)), 0.01f);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LOBE_MATERIAL_HLSLI_
