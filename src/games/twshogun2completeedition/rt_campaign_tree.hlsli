/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWSHOGUN2COMPLETEEDITION_RT_CAMPAIGN_TREE_HLSLI_
#define SRC_GAMES_TWSHOGUN2COMPLETEEDITION_RT_CAMPAIGN_TREE_HLSLI_

// The campaign map's trees (BBB96766, one vertex shader for the G-buffer and the shadow maps): its input signature, by its listing. An
// instance is v5: its place and, in w, its scale, which turns it too.
#define RT_CAMPAIGN_TREE_INPUTS \
  float4 v0 : POSITION0,        \
  float2 v1 : TEXCOORD0,        \
  float4 v2 : NORMAL0,          \
  float4 v3 : TEXCOORD1,        \
  float4 v4 : TEXCOORD2,        \
  float4 v5 : POSITION1,

// The instance's world rows: the game's turn about y by (scale - 1) x 15.707964 (5 pi), its scale and its place.
void CampaignTreeRows(float4 instance, out float4 row0, out float4 row1, out float4 row2) {
  float sine;
  float cosine;
  sincos((instance.w - 1.f) * 15.707964f, sine, cosine);
  row0 = float4(cosine * instance.w, 0.f, -sine * instance.w, instance.x);
  row1 = float4(0.f, instance.w, 0.f, instance.y);
  row2 = float4(sine * instance.w, 0.f, cosine * instance.w, instance.z);
}

#endif  // SRC_GAMES_TWSHOGUN2COMPLETEEDITION_RT_CAMPAIGN_TREE_HLSLI_
