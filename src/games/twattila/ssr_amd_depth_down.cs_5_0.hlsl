/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// AMD's screen-space reflections (ssr_amd.hlsli), each further level of their depth pyramid: the nearest (the smallest depth) of
// 2 x 2 texels of the level before [AMD: FidelityFX SSSR 1.3 DepthDownsample.hlsl SpdReduce4; FFX_SPD_OPTION_LINEAR_SAMPLE off].
#define SSR_NEAREST(a, b) min(a, b)
#include "./ssr_depth_down.cs_5_0.hlsl"
