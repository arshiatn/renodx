/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The game's blur of its reflections (shaders/reflections_blur_*: two passes of 9 taps) where the rays traced the
// whole reflection (rt_reflection_flags.y): their light is one sample of the lobe or already denoised, and NVIDIA's
// reflections have no blur behind them (RTXPT Shaders/IntroSample/RTReflections.hlsl:13-14), so those pixels take the
// centre's light alone. Without RENODX_ATTILA_REFLECT the three shaders are the game's code.
#ifndef SRC_GAMES_TWATTILA_RT_REFLECTION_BLUR_HLSLI_
#define SRC_GAMES_TWATTILA_RT_REFLECTION_BLUR_HLSLI_

#ifdef RENODX_ATTILA_REFLECT
#include "./rt_reflection.hlsli"

// Whether a pixel takes the rays' light in place of the taps. `material`: the G-buffer's third target's w (its flag 4: water,
// which has the rays' light only while it was traced from its own surface); `pass_flags`: g_flags, the same value as the
// reflection pass's own. With its reflectance 1 (4), colour 1 (8) or gloss 1 (16) set the rays' mark does not hold: the
// weight behind it was worked out without them.
bool RtBlurSkipped(float2 render_pixel, float material, int pass_flags) {
  if (rt_reflection_flags.y == 0u || (pass_flags & 28) != 0) return false;
  if (((uint)floor(material * 255.f + 0.5f) & 4u) != 0u && !RtWaterReflections()) return false;
  return RtTracedHere(render_pixel, 0.f);  // no roughness to give: with flags.y set the mark alone decides
}
#endif

#endif  // SRC_GAMES_TWATTILA_RT_REFLECTION_BLUR_HLSLI_
