/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The one pass with GT-VBAO (gtvb_unified.hlsli, R-745): the Light Bounce's trace gathering what Attila's AO pass
// (ao_bitmask_gtvb) recorded this frame, today's trace where it recorded nothing usable.
#include "./shared.h"
#define GTVB_UNIFIED 1
#include "./light_bounce.hlsli"
#include "./light_bounce_trace.hlsli"
