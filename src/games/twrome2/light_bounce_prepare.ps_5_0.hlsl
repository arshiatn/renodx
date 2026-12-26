/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): Attila's prepare pass (twattila/light_bounce.hpp), each pixel's diffuse colour by its own lighting
// model, as Rome II's apply has it: skin by the game's stencil (twattila/material_id.hpp Stencil).
Texture2D<uint2> game_stencil : register(t48);  // the stencil in g
#define BOUNCE_DIFFUSE_RULE(texel) (((game_stencil.Load(int3(texel, 0)).g & 3u) == 3u) ? 1.f : 0.f)
#include "../twattila/light_bounce_prepare.ps_5_0.hlsl"
