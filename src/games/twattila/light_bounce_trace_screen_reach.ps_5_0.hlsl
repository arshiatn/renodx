/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): the trace with the published reach (light_bounce_trace.hlsli), Attila 64's.
#define LIGHT_BOUNCE_SCREEN_REACH
// Attila's depth buffer is cleared to 1 (standard z).
#define BOUNCE_SKY_DEPTH 1.f
#include "./light_bounce_trace.ps_5_0.hlsl"
