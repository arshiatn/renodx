/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The unified mode's ReSTIR PT module: how many of the 288 pixels around each show the same path (R-1865 step P-0,
// b_u3d_1215 section 13), which the next frame's temporal pass cuts the history by. RTXDI-Library 3.2 (NVIDIA RTX SDKs License;
// build\downloads) over our bridge, written from RTXDI FullSample's pass. This software contains source code provided by
// NVIDIA Corporation.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/ComputeDuplicationMap.hlsl:23-30.
#include "./rt_rtxdi_pt_bridge.hlsli"
#define RTXDI_PT_ENABLE_DUPLICATION_MAP_COUNT
#include "Rtxdi/PT/DuplicationMap.hlsli"

[numthreads(RTXDI_PT_DUPMAP_GROUP_SIZE, RTXDI_PT_DUPMAP_GROUP_SIZE, 1)]
void main(uint2 group : SV_GroupID, uint2 local_index : SV_GroupThreadID) { RTXDI_PTComputeDuplicationMap(group, local_index, uint2(width, height)); }
