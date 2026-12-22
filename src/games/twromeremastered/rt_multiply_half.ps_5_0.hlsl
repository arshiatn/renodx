/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// rt_multiply into the game's half-size shadow mask (Shadow Resolution Low and Medium): each texel takes the visibility at
// 2x + 1, 2y + 1, the texel whose depth the game's own resolve (CSMResolvePS) reads for it.
#define RT_MULTIPLY_STEP 2
#include "./rt_multiply.ps_5_0.hlsl"
