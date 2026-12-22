/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The lights' powers and the picks by them, for Torch Light in Path-Traced GI (a paths request's two passes before
// rt_regir_presample, rt_d3d12.hpp): b4's lights' powers into light_pdf, a texel a light, with the MIP chain NVIDIA's
// RTXDI-Library 3.2 walks down, then (LIGHT_POWER_TILES) its power tiles, RIS picks by power (RTXDI_PresampleLocalLights; NVIDIA
// RTX SDKs License, compiled from the unmodified copy build.ps1 finds: not part of this file). The ReGIR cells take
// their candidates from a tile, a surface outside the onion its picks. This software contains source code provided by
// NVIDIA Corporation.
// Build (build.ps1, with its RTXDI copy): dxc -T cs_6_5 -D PATH_REGIR -I <RTXDI>\Include -Fh rt_light_pdf.h
// -Vn RT_LIGHT_PDF; with -D LIGHT_POWER_TILES -Fh rt_light_power_tiles.h -Vn RT_LIGHT_POWER_TILES.
#include "./rt_scene.hlsli"
#include "./rt_rtxdi_bridge.hlsli"
#include "Rtxdi/LightSampling/PresamplingFunctions.hlsli"

// rtxdi::ComputePdfTextureSize(128 lights): 16 x 8, 5 MIPs (rt_d3d12.hpp LIGHT_PDF_SIZE).
static const uint2 LIGHT_PDF_SIZE = uint2(16u, 8u);
static const uint LIGHT_PDF_MIPS = 5u;

#if defined(LIGHT_POWER_TILES)
Texture2D light_pdf : register(t23);

// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/Presampling/PresampleLights.hlsl:17 a thread a tile's
// place, RTXDI_PresampleLocalLights over the local-light region.
[numthreads(256, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  RTXDI_RandomSamplerState rng = RabSampler(uint4(id.xy, frame, DIM_REGIR_BUILD + 2u));
  RTXDI_PresampleLocalLights(rng, light_pdf, LIGHT_PDF_SIZE, id.y, id.x, RegirLights(), RegirLightTiles());
}
#else
RWTexture2D<float> light_pdf_mips[LIGHT_PDF_MIPS] : register(u114);

groupshared float powers[128];

// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/PrepareLights.hlsl:206-211 a light's flux at its Z-curve place, and
// MIPs that are averages. One group writes the chain: the lights below a texel of MIP n are 4^n in a row on that curve.
[numthreads(16, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint light = RTXDI_ZCurveToLinearIndex(id.xy);
  // [OURS: the game's lights have no fixed flux, their falloff ends at their reach. NVIDIA's point light: 4 pi x its light
  // x the distance squared, the same at every distance (PolymorphicLight.hlsli:201-204, :261-264 GetPower). Here its mean
  // over the distances to the reach: the colour x 4 pi reach^2 / 30 (linear / 12); the constant falls out of the picks.]
  // guard output: a negative colour the addon sends counts as 0, as LightArriving's (rt_scene.hlsli); box O-MA3 (the
  // census of AddLocalLight colours).
  const float reach = lights[light].w;
  powers[light] = (light < light_count) ? Luminance(max(light_colours[light].rgb, 0.f)) * reach * reach * (LightLinear(light) ? 2.5f : 1.f) : 0.f;
  GroupMemoryBarrierWithGroupSync();
  [unroll]
  for (uint mip = 0u; mip < LIGHT_PDF_MIPS; ++mip) {
    if (any(id.xy >= max(LIGHT_PDF_SIZE >> mip, 1u))) return;
    const uint first = light << (2u * mip);
    const uint last = min(first + (1u << (2u * mip)), 128u);
    float sum = 0.f;
    [loop]
    for (uint below = first; below < last; ++below) sum += powers[below];
    light_pdf_mips[mip][id.xy] = sum / (float)(last - first);
  }
}
#endif
