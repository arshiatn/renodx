/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): the apply where the bounce texel is this pixel and a denoiser works on it: its texel
// alone, no window (light_bounce_apply.hlsli).
#define LIGHT_BOUNCE_DIRECT
#define LIGHT_BOUNCE_MODELS
#include "./light_bounce_apply.ps_5_0.hlsl"
