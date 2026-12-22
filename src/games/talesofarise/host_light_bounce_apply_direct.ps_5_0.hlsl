/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (GT-VBGI, Experimental): the apply where the bounce texel is this pixel and NRD denoised it: its texel
// alone, no window (twattila/light_bounce_apply.hlsli; talesofarise_dlss/ue_light_bounce.hpp).
#define LIGHT_BOUNCE_DIRECT
#include "./host_light_bounce_apply.ps_5_0.hlsl"
