/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The torches' ReGIR cells (PT DI step 3, T2; once a frame, before the first pass that picks from them, rt_d3d12.hpp
// BuildTorchCells): a thread a cell slot, NVIDIA's RTXDI-Library 3.2 ReGIR build
// (RTXDI_PresampleLocalLightsForReGIR; NVIDIA RTX SDKs License, compiled from the unmodified copy build.ps1 finds: not
// part of this file) over the whole list through rt_rtxdi_bridge.hlsli. This software contains source code provided by
// NVIDIA Corporation.
// Build (build.ps1, with its RTXDI copy): dxc -T cs_6_5 -D PATH_REGIR -I <RTXDI>\Include -Fh rt_regir_presample.h
// -Vn RT_REGIR_PRESAMPLE.
#include "./rt_scene.hlsli"
#include "./rt_rtxdi_bridge.hlsli"
#include "Rtxdi/LightSampling/PresamplingFunctions.hlsli"

// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/Presampling/PresampleReGIR.hlsl:25 the ReGIR build
// pass: a thread a cell slot, RTXDI_PresampleLocalLightsForReGIR over the local-light region.
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  // Two samplers as RTXDI's build has them, seeded by RabSampler: a slot's own, and one shared by 256 slots, which picks
  // the candidates' power tile [NV: RTXDI Samples/FullSample/Shaders/LightingPasses/Presampling/PresampleReGIR.hlsl:22-23].
  RTXDI_RandomSamplerState rng = RabSampler(uint4(id.xy, frame, DIM_REGIR_BUILD));
  RTXDI_RandomSamplerState coherent = RabSampler(uint4(id.x >> 8u, 0u, frame, DIM_REGIR_BUILD + 1u));
  RTXDI_PresampleLocalLightsForReGIR(rng, coherent, id.x, RegirLights(), RegirLightTiles(), regir);
}
