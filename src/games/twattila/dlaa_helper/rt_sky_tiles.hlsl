/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sky's tiles for the direct light's memory (R-2545; before each frame's rt_di_initial with the sky's map, rt_d3d12.hpp Di) and, in
// builds with CONTROL_SKY_TILES, for ReSTIR PT's new paths (before rt_pt_initial; the same map and frame give the same tiles): picks of the
// map's texels by their importance (rt_env.hlsli env_importance), each with one over its chance. NVIDIA's RTXDI-Library 3.2
// RTXDI_PresampleEnvironmentMap (NVIDIA RTX SDKs License, compiled from the unmodified copy build.ps1 finds: not part of this file).
// This software contains source code provided by NVIDIA Corporation.
// Build (build.ps1, with its RTXDI copy): dxc -T cs_6_5 -D PATH_REGIR -I <RTXDI>\Include -Fh rt_sky_tiles.h -Vn RT_SKY_TILES.
#include "./rt_scene.hlsli"
#include "./rt_env.hlsli"
#define SKY_TILES
#include "./rt_rtxdi_bridge.hlsli"

// The library's name for the texture it walks down, as rt_env.hlsli declares this one.
#undef RTXDI_TEX2D
#define RTXDI_TEX2D Texture2D<float>
#include "Rtxdi/LightSampling/PresamplingFunctions.hlsli"

// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/Presampling/PresampleEnvironmentMap.hlsl:17 a thread a tile's place.
[numthreads(256, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  RTXDI_RandomSamplerState rng = RabSampler(uint4(id.xy, frame, DIM_REGIR_BUILD + 3u));  // + 2 is the power tiles' (rt_light_pdf.hlsl)
  RTXDI_PresampleEnvironmentMap(rng, env_importance, ENV_IMPORTANCE_SIZE, id.y, id.x, SkyTiles());
}
