/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// sss_bend_extended_find_short_precise without the block skip (BEND_SSS_NO_SKIP: its bytes before the skip), where
// screen_space_shadows.hpp's BendShader finds the skip slower.
#define BEND_SSS_NO_SKIP
#include "./sss_bend_extended_find_short_precise.cs_5_0.hlsl"
