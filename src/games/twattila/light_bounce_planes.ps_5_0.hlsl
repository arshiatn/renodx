/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): the planes (light_bounce_planes.hlsli) of Attila's depth buffer (light_bounce.hlsli).
// Attila's depth buffer is cleared to 1 (standard z).
#define BOUNCE_SKY_DEPTH 1.f
#include "./light_bounce.hlsli"

// What is lit alike from both sides, by the mark its draw left in the game's stencil (material_id.hpp MARK_STRAND without MARK_UNIT's bit).
// None bound: nothing is.
#if defined(LIGHT_BOUNCE_MSAA)
Texture2DMS<uint2> game_stencil : register(t48);  // the stencil in g
#define BOUNCE_LIT_ALIKE(texel) ((game_stencil.Load(texel, bounce_sample).g & 0x30u) == 0x10u)
#else
Texture2D<uint2> game_stencil : register(t48);
#define BOUNCE_LIT_ALIKE(texel) ((game_stencil.Load(int3(texel, 0)).g & 0x30u) == 0x10u)
#endif
#include "./light_bounce_planes.hlsli"
