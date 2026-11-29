/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// sss_bend_extended_auto_find_steps with groupshared for 1920 samples (S1): where the 512 tier (sss_bend.cs_5_0.hlsl) cannot hold the march
// (screen_space_shadows.hpp's BendShader picks).
#define SAMPLE_COUNT 1920
#include "./sss_bend_extended_auto_find_steps.cs_5_0.hlsl"
