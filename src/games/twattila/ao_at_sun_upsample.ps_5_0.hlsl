/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Ambient Occlusion Visibility Bitmask: into the sun draws' texture from the addon's results, drawn at the sun draw where the game's
// own pass does not run (twattila/ao_at_sun.hpp), compiled from that pass's file.
#define AO_BITMASK
#define AO_UPSAMPLE
#define AO_AT_SUN
#include "./shaders/ssao00_0xBD389EF1.ps_5_0.hlsl"
