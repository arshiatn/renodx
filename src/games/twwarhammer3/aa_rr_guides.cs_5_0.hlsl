/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's anti-aliasing shader aa_rr_guides (twattila/anti_aliasing.hpp).
// Its G-buffer's gloss is not known to come out of an sRGB view: 1 - gloss stays its roughness.
#define TW_RR_PLAIN_GLOSS
#include "../twattila/aa_rr_guides.cs_5_0.hlsl"
