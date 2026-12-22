/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Private, in place of the game's hair motion shader 0x27346B2F (hair_motion.hlsli). [OURS: RTX Remix takes the draw's own
// reference as it is; here the colour stays blended, so just over a small reference the background dominates (DLSS-RR
// Integration Guide 3.4.1).] At least one half.
cbuffer PER_BATCH : register(b0) {
  float4 PBAlphaTest : packoffset(c0);
  float4 AmbientOpPB : packoffset(c2);
}

cbuffer PER_MATERIAL : register(b3) {
  float4 HairParams : packoffset(c6);
}

#define HAIR_CUTOFF max(PBAlphaTest.w, 0.5f)
#include "./hair_motion.hlsli"
