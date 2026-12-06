/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// sss_bend_lights_short_precise without the block skip (BEND_SSS_NO_SKIP), where screen_space_lights.hpp's light pick finds
// the skip slower.
#define BEND_SSS_NO_SKIP
#include "./sss_bend_lights_short_precise.cs_5_0.hlsl"
