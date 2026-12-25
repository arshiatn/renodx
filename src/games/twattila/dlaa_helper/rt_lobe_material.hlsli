/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What NVIDIA's material does to a reflection besides its Fresnel (../material_shine.hlsli MaterialShineFresnel): the light the
// lobe loses between its own facets, and the share the built-in filter divides out. RTXPT's method written new here.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LOBE_MATERIAL_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LOBE_MATERIAL_HLSLI_

#include "../material_shine.hlsli"
#include "../rr_specular.hlsli"

// dlaa_bridge.h Shared::specular_f0: F0 to the power 1 / 2.2 in 8 bits.
float3 LobeF0(float3 coded) { return pow(coded, 2.2f); }

// What the lobe loses between its own facets, given back [NV: RTXPT DeferredLightingCombine.hlsl:93-104]. `whole_weight`: the
// lobe's integral with a Fresnel of 1, her table's x + y (rt_path.hlsli LobeMeanWeight). The mean over the half sphere takes the
// Fresnel's own far end (MaterialShineFresnel's). Not material_shine.hlsli's MaterialShineBounces: that is her path tracer's form.
float3 ManyBounces(float3 f0, float whole_weight) {
  const float lost = 1.f - whole_weight;
  const float3 mean = f0 + (saturate(50.f * f0.g) - f0) / 21.f;
  return 1.f + mean / (1.f - lost * mean) * lost;
}

// The built-in filter's: divided out before its history, multiplied in after it [NV: dxvk-remix demodulate.comp.slang:49-53, :69-70,
// albedo brdf.slangh:703-713; the floor on both sides: RTXDI FullSample ShadingHelpers.hlsli:119-122, CompositingPass.hlsl:98-102].
// Remix's factor of roughness is left out, as in RTXDI. `normal`: the guide's own, on both sides (no pass bends it where this
// filter runs).
float3 FilterFactor(float3 f0, float alpha, float3 normal, float3 view) {
  return max(RrSpecularAlbedo(f0, sqrt(alpha), dot(normal, view)), 0.01f);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LOBE_MATERIAL_HLSLI_
