/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's anti-aliasing shader aa_dlaa_prepare (twattila/anti_aliasing.hpp). Before the tone mapper it takes the lit scene, as
// Attila's; after it Rome II's anti-aliasing takes hdr_to_screen's output (the tone mapper EE1DA45C draws into R11G11B10, which it
// skips there), the display's encoding: decoded at the frame's gamma (Settings::encoded_frame).
#define TW_AA_SKY_AT_INFINITY 0  // this game's sky was not looked at yet
#include "../twattila/aa_dlaa_prepare.cs_5_0.hlsl"
