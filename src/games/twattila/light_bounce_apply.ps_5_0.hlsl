/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): the apply (light_bounce_apply.hlsli) on Attila's G-buffer (light_bounce.hlsli).
// Attila's and Thrones' painted overlay; the other engines' builds of this file name no lighting models and have none.
#if defined(LIGHT_BOUNCE_MODELS) && !defined(BOUNCE_OVERLAY)
#define BOUNCE_OVERLAY BOUNCE_OVERLAY_ATTILA
#endif
#include "./light_bounce.hlsli"
#include "./light_bounce_apply.hlsli"
