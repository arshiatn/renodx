/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The unified mode's ReSTIR PT module: how long each pixel has shown its path, averaged over space and time (R-1865 step P-0,
// b_u3d_1215 section 13), the odds the final pass takes the pixel's own new path by. RTXDI-Library 3.2 (NVIDIA RTX SDKs License;
// build\downloads) over our bridge, written from RTXDI FullSample's pass. This software contains source code provided by
// NVIDIA Corporation.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/ComputeSmoothedDuplicationMap.hlsl:32-57 (the
// temporal pass's motion; none at the sky, as its motion texture's clear). Without a last frame (PT_HISTORY) no pixel has a place on
// it, so the library's own branch for the first frame starts the map from this frame's
// (spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/DuplicationMap.hlsli:100-104). [OURS] 36: PT_HISTORY asks for it;
// FullSample's pass asks only whether the place lies on the picture (:51-53).
#include "./rt_rtxdi_pt_bridge.hlsli"
#include "Rtxdi/PT/DuplicationMap.hlsli"

[numthreads(16, 16, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  if (any(pixel >= uint2(width, height))) return;
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  const float2 motion = RAB_IsSurfaceValid(surface) ? PtMotion(pixel, surface.position, surface.view_depth).xy : 0.f;
  const int2 previous = int2(round(float2(pixel) + motion));
  const bool previous_valid = (g_Const.flags & PT_HISTORY) != 0u && all(previous >= 0) && all(previous < int2(width, height));
  RTXDI_PTComputeSmoothedDuplicationMap(pixel, uint2(width, height), g_Const.restirPT.decorrelation.decorrelationEmaFactor, previous, previous_valid);
}
