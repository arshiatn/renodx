/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): light_bounce_open where the bounce is taken from this very texel too (light_bounce.hpp Shown: Full, behind
// a denoiser or under Ray Reconstruction): no window.
#define LIGHT_BOUNCE_DIRECT
#include "./light_bounce_open.ps_5_0.hlsl"
