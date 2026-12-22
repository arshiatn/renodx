/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The unified mode's ReSTIR PT module, Matched ReSTIR Neighbours: up to four alike neighbours a pixel for the spatial pass
// (R-1865 step P-0, b_u3d_1215 section 13; built with PT_MATCHED). RTXDI-Library 3.2 (NVIDIA RTX SDKs License;
// build\downloads) over our bridge, written from RTXDI FullSample's pass. This software contains source code provided by
// NVIDIA Corporation.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/SpatialNeighborSelection.hlsl:18-29.
#include "./rt_rtxdi_pt_bridge.hlsli"
#include "Rtxdi/PT/SpatialNeighborSelection.hlsli"

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  if (any(pixel >= uint2(width, height))) return;
  RTXDI_PTSpatialNeighborSelection(pixel, uint2(width, height), g_Const.runtime.frameIndex, g_Const.restirPT.spatialResampling.numSpatialSamples);
}
