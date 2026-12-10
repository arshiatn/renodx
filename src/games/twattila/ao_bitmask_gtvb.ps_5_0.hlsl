/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The one pass with GT-VBAO (gtvb_unified.hlsli, R-745): Attila's ambient occlusion (ao_bitmask) whose march also
// records for the Light Bounce, compiled from that pass's file.
#define AO_BITMASK
#define GTVB_UNIFIED 1
#include "./shaders/ssao00_0xBD389EF1.ps_5_0.hlsl"
