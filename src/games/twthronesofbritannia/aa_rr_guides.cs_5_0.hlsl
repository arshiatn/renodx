/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's anti-aliasing shader aa_rr_guides (twattila/anti_aliasing.hpp).
// Skin (stencil & 15 = 3, which its draws alone write): its colour as it is and its highlight's scale for the specular colour, as
// the game's skin lights read them (77586F30, 90981DA1); channel 3 is its mask there.
#define TW_RR_MODELS
#include "../twattila/aa_rr_guides.cs_5_0.hlsl"
