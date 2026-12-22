/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's Softer Away from the Caster: sss_soft.cs_5_0.hlsl with sss_soft.hlsli's percentage-closer soft shadows in the
// paper's whole form (Fernando 2005); screen_space_shadows.hpp takes it where an add-on embeds it. sss_soft.cs_5_0.hlsl
// alone stays the form the other add-ons include, their bytes as they were.
#define SSS_SOFT_PCSS
#include "./sss_soft.cs_5_0.hlsl"
