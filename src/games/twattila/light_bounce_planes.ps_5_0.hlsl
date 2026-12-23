/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): the planes (light_bounce_planes.hlsli) of Attila's depth buffer (light_bounce.hlsli).
// Attila's depth buffer is cleared to 1 (standard z).
#define BOUNCE_SKY_DEPTH 1.f
#include "./light_bounce.hlsli"
#include "./light_bounce_planes.hlsli"
