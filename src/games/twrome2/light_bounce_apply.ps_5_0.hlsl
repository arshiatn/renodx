/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): Attila's apply (twattila/light_bounce.hpp).
// Each lighting model's own diffuse colour: SunDraw::diffuse_rule, the skin model's not squared.
#define LIGHT_BOUNCE_MODELS
#define BOUNCE_OVERLAY BOUNCE_OVERLAY_ROME2
#include "../twattila/light_bounce_apply.ps_5_0.hlsl"
