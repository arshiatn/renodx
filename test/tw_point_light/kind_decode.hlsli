/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// W-L1 stage 1 (designs/d_r1639_1217.md 3.2, 6.1): a light's bridge v38 kind word as both probes decode it, test-local
// until R-1639's helper code (stage 2 calls the helper's LightLinear / LightLowDef in DiLight instead). Bit 0 the
// falloff (linear), bit 1 the light's slm main-view draw lowdef, bit 2 its skinlm one's.
#ifndef TEST_TW_POINT_LIGHT_KIND_DECODE_HLSLI_
#define TEST_TW_POINT_LIGHT_KIND_DECODE_HLSLI_

#include "../../src/games/twattila/tw_point_light.hlsli"

static const uint KIND_LINEAR = 1u;
static const uint KIND_LOWDEF_SLM = 2u;
static const uint KIND_LOWDEF_SKIN = 4u;

// The decode modes: the design's, and its controls' mutants (each must change lit values in its variants).
static const uint DECODE_DESIGN = 1u;
static const uint DECODE_MUTANT_BIT0 = 2u;      // C-W3: lowdef read from bit 0 (the falloff bit)
static const uint DECODE_MUTANT_SLM_BIT = 3u;   // C-W5: the slm bit read for every model

bool KindLinear(uint kind) {
  return (kind & KIND_LINEAR) != 0u;
}

bool KindLowDef(uint kind, uint model, uint mode) {
  if (mode == DECODE_MUTANT_BIT0) return (kind & KIND_LINEAR) != 0u;
  if (mode == DECODE_MUTANT_SLM_BIT) return (kind & KIND_LOWDEF_SLM) != 0u;
  return (kind & ((model == TW_POINT_LIGHT_SKIN) ? KIND_LOWDEF_SKIN : KIND_LOWDEF_SLM)) != 0u;
}

#endif  // TEST_TW_POINT_LIGHT_KIND_DECODE_HLSLI_
