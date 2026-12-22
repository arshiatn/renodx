/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Private, in place of the game's hair motion shader 0xCE8ADDAF (hair_motion.hlsli). ThinHairThreshold is also where the
// game writes the same hair's depth (0x5EEBC7F6).
cbuffer PER_BATCH : register(b0) {
  float4 AmbientOpPB : packoffset(c1);
}

cbuffer PER_MATERIAL : register(b3) {
  float4 HairParams : packoffset(c6);
  float ThinHairThreshold : packoffset(c10);
}

#define HAIR_CUTOFF ((ThinHairThreshold > 0.f) ? ThinHairThreshold : 0.5f)
#include "./hair_motion.hlsli"
