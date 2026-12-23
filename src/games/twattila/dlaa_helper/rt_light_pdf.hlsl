/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The torches' powers and the picks by them, before rt_regir_presample (rt_d3d12.hpp BuildTorchCells): the whole list's powers
// into light_pdf, a texel a torch, then (LIGHT_POWER_MIPS) the MIP chain NVIDIA's RTXDI-Library 3.2 walks down, then
// (LIGHT_POWER_TILES) its power tiles, RIS picks by power (RTXDI_PresampleLocalLights; NVIDIA RTX SDKs License, compiled from
// the unmodified copy build.ps1 finds: not part of this file). The ReGIR cells take their candidates from a tile, a surface
// outside the onion its picks. This software contains source code provided by NVIDIA Corporation.
// Build (build.ps1, with its RTXDI copy): dxc -T cs_6_5 -D PATH_REGIR -I <RTXDI>\Include -Fh rt_light_pdf.h
// -Vn RT_LIGHT_PDF; with -D LIGHT_POWER_MIPS=0 (MIPs 1 to 5) rt_light_power_mips.h RT_LIGHT_POWER_MIPS, with =5 (6 to 8)
// rt_light_power_mips_5.h RT_LIGHT_POWER_MIPS_5; with -D LIGHT_POWER_TILES rt_light_power_tiles.h RT_LIGHT_POWER_TILES.
#include "./rt_scene.hlsli"
#include "./rt_rtxdi_bridge.hlsli"
#include "Rtxdi/LightSampling/PresamplingFunctions.hlsli"

// rtxdi::ComputePdfTextureSize(LISTED_ROOM torches): 256 x 128, 9 MIPs (rt_d3d12.hpp LIGHT_PDF_SIZE).
static const uint2 LIGHT_PDF_SIZE = uint2(256u, 128u);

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
static const uint LIGHT_PDF_MIPS = 9u;
RWTexture2D<float> light_pdf_mips[5] : register(u114);        // MIPs 0 to 4
RWTexture2D<float> light_pdf_mips_small[4] : register(u165);  // MIPs 5 to 8

#if defined(LIGHT_POWER_MIPS)
static const uint GROUP = 16u;

// A place of the Z curve's averages (a group's 16 x 16 texels of the first MIP it writes): the texels below a texel of the
// n-th MIP after it are 4^n in a row there.
groupshared float averages[GROUP * GROUP];

// The MIP chain, averages of 2 x 2 texels from MIP LIGHT_POWER_MIPS on, five MIPs a pass; a texel outside the texture counts as 0
// [NV: RTXDI fdbd9b3 Samples/FullSample/Source/RenderPasses/GenerateMipsPass.cpp:74 five a pass,
// Shaders/PreprocessEnvironmentMap.hlsl:71-190 its arithmetic]. The averages pass through group memory, not its wave reads, which
// need 16 lanes [NV: Donut shaders/passes/mipmapgen_cs.hlsl:77-131].
[numthreads(GROUP * GROUP, 1, 1)]
void main(uint3 group : SV_GroupID, uint index : SV_GroupIndex) {
  const uint2 texel = group.xy * GROUP + RTXDI_LinearIndexToZCurve(index);
  float sum = 0.f;
  [unroll]
  for (uint corner = 0u; corner < 4u; ++corner) {
    const uint2 source = texel * 2u + uint2(corner & 1u, corner >> 1u);
#if LIGHT_POWER_MIPS == 0
    if (all(source < LIGHT_PDF_SIZE)) sum += light_pdf_mips[0][source];
#else
    if (all(source < max(LIGHT_PDF_SIZE >> 5u, 1u))) sum += light_pdf_mips_small[0][source];
#endif
  }
  averages[index] = sum * 0.25f;
#if LIGHT_POWER_MIPS == 0
  light_pdf_mips[1][texel] = averages[index];
#else
  light_pdf_mips_small[1][texel] = averages[index];
#endif
  [unroll]
  for (uint mip = 2u; mip <= 5u && LIGHT_POWER_MIPS + mip < LIGHT_PDF_MIPS; ++mip) {
    const uint below = 1u << (2u * (mip - 2u));
    GroupMemoryBarrierWithGroupSync();
    if ((index & (4u * below - 1u)) != 0u) continue;
    averages[index] = (averages[index] + averages[index + below] + averages[index + 2u * below] + averages[index + 3u * below]) * 0.25f;
#if LIGHT_POWER_MIPS == 0
    if (mip < 5u) {
      light_pdf_mips[mip][texel >> (mip - 1u)] = averages[index];
    } else {
      light_pdf_mips_small[0][texel >> (mip - 1u)] = averages[index];
    }
#else
    light_pdf_mips_small[mip][texel >> (mip - 1u)] = averages[index];
#endif
  }
}
#else
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/PrepareLights.hlsl:206-211 a light's flux at its Z-curve place.
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint light = RTXDI_ZCurveToLinearIndex(id.xy);
  float power = 0.f;
  if (light < listed_lights) {
    const ListedLight torch = ListedLightOf(light, false);
    // [OURS: the game's lights have no fixed flux, their falloff ends at their reach. NVIDIA's point light: 4 pi x its light
    // x the distance squared, the same at every distance (PolymorphicLight.hlsli:201-204, :261-264 GetPower). Here its mean
    // over the distances to the reach: the colour x 4 pi reach^2 / 30 (linear / 12); the constant falls out of the picks.]
    // A real torch's is NVIDIA's: its light at 1 m, the same at every distance [NV: RTXPT PolymorphicLight.hlsli:299-301]; a
    // list's torches are all real or none, so the smooth fit falls out too.
    // guard output: a negative colour the addon sends counts as 0, as LightArriving's (rt_scene.hlsli); box O-MA3 (the
    // census of AddLocalLight colours).
    const float linear_share = ((torch.kind & TORCH_REAL) != 0u) ? (TORCH_FIT_LINEAR / TORCH_FIT_SMOOTH) : 2.5f;
    power = Luminance(max(torch.colour, 0.f)) * torch.place.w * torch.place.w * (((torch.kind & LIGHT_LINEAR) != 0u) ? linear_share : 1.f);
  }
  light_pdf_mips[0][id.xy] = power;
}
#endif
#endif
