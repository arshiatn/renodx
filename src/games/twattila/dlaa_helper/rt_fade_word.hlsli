/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What is left of a placed thing while the game fades it out. rt_place.cs_6_5.hlsl writes it into the instance's own 24 bits
// (InstanceContributionToHitGroupIndex: no ray here has a hit group), so that every pass has it at a candidate without a buffer, also in last
// frame's scene [NV: dxvk-remix a437ee8 rtx_accel_manager.cpp:1428-1429 keeps an instance's flags beside its number the same way]. A
// thing that does not fade has its frame there, the CPU's instances their place: both far under the mark.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FADE_WORD_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FADE_WORD_HLSLI_

static const uint FADE_MARK = 0x800000u;
static const uint FADE_BY_NUMBER = 0x200000u;  // its share of the pixels meets it (rt_scene.hlsli FadeNumber); else its mask's value is times the share
static const uint FADE_ASKS_MASK = 0x400000u;  // its mask cuts it too
static const uint FADE_SHARE_SHIFT = 13u;
static const uint FADE_WHOLE = 255u;
static const uint FADE_FRAMES = 0x1FFFu;  // the frame it was drawn in, its low bits

// A leaf or a blade that the game drew blended in its picture (rt_see_through.hlsl, which has a scene of its own for them), fading or not.
static const uint BLENDED_MARK = 0x400000u;
static const uint BLENDED_FADING_MARK = 0x1000u;
bool DrawnBlended(uint word) { return (word & (((word & FADE_MARK) != 0u) ? BLENDED_FADING_MARK : BLENDED_MARK)) != 0u; }

float FadeShare(uint word) { return float((word >> FADE_SHARE_SHIFT) & FADE_WHOLE) / float(FADE_WHOLE); }

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FADE_WORD_HLSLI_
