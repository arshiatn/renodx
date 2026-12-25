/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// twattila's shader aa_rr_guides (the shared passes Divinity 2's graphics page and ray tracing embed by name).
// Its G-buffer's gloss is not known to come out of an sRGB view: 1 - gloss stays its roughness.
#define TW_RR_PLAIN_GLOSS
#include "../twattila/aa_rr_guides.cs_5_0.hlsl"
