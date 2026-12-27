/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// aa_dlaa_prepare for the scene before the tone mapper (dlaa.hpp): the game's R11G11B10_FLOAT target, gamma 2.2 in it
// (resolve.hlsli). Its largest value, 64512, decodes far past a half float.
#define TW_AA_LARGEST 65504.f
#define TW_AA_SKY_AT_INFINITY 0  // this game's sky was not looked at yet
#include "../twattila/aa_dlaa_prepare.cs_5_0.hlsl"
