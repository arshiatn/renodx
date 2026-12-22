/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): the apply for the game's MSAA once per pixel with each lighting model's own diffuse colour
// (light_bounce.hlsli).
#define LIGHT_BOUNCE_MODELS
#define LIGHT_BOUNCE_RESOLVED
#include "./light_bounce_apply_ms_pixel.ps_5_0.hlsl"
