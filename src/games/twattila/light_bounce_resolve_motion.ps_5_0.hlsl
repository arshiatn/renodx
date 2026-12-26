/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): the resolve that follows what moves on its own (light_bounce_history.hlsli BOUNCE_OWN_MOTION), Attila 64's.
#define BOUNCE_OWN_MOTION
#define LIGHT_BOUNCE_SHORT_HISTORY
#include "./light_bounce_resolve.ps_5_0.hlsl"
