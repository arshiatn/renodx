/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): the prepare with each pixel's own lighting model for its diffuse colour (light_bounce.hlsli): one
// draw holds them all, so by the game's stencil (material_id.hpp; its skin draws test 3 under the read mask 3). None bound (no
// stencil read this frame): 0, the standard model's.
Texture2D<uint> material_id : register(t48);
#define BOUNCE_DIFFUSE_RULE(texel) (((material_id.Load(int3(texel, 0)) & 3u) == 3u) ? 1.f : 0.f)
#include "./light_bounce_prepare.ps_5_0.hlsl"
