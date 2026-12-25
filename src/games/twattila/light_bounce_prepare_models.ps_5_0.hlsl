/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): the prepare with each pixel's own lighting model for its diffuse colour (light_bounce.hlsli): one
// draw holds them all, so by the game's stencil (material_id.hpp Stencil; its skin draws test 3 under the read mask 3), whatever
// the anti-aliasing but the game's MSAA: its prepare (light_bounce_prepare_ms_sky) keeps the standard model's.
Texture2D<uint2> game_stencil : register(t48);  // the stencil in g
#define BOUNCE_DIFFUSE_RULE(texel) (((game_stencil.Load(int3(texel, 0)).g & 3u) == 3u) ? 1.f : 0.f)
// Attila's depth buffer is cleared to 1 (standard z), as the trace has it (light_bounce_trace_screen_reach).
#define BOUNCE_SKY_DEPTH 1.f
#include "./light_bounce_prepare.ps_5_0.hlsl"
