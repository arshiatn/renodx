/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): the prepare for the game's MSAA where the light buffer holds the sky already, as Attila's does:
// left out of a texel's mean (light_bounce_prepare.hlsli), as light_bounce_prepare_models has it without MSAA.
#define BOUNCE_SKY_DEPTH 1.f
#include "./light_bounce_prepare_ms.ps_5_0.hlsl"
