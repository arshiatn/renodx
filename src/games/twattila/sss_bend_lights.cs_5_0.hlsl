/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Torch and Fire Shadows' own form of the extended march (R-817, round_notes plan_1117 designs\d_sssl_1205.md):
// the light mode alone, with the cull sphere (L1) and the march ending at the light's screen point (L2)
// (bend_sss_gpu.hlsli BEND_SSS_LIGHT_FORM); its picture as sss_bend_extended's light mode, to the bit.
#define SSS_LIGHT_FORM
#include "./sss_bend_extended.cs_5_0.hlsl"
