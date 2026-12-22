/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Shogun 2 ray tracing: a placed campaign tree of the shadow pass (its first instance) in world space for the stream output, as the
// game's vertex shader places it (BBB96766), with the UV of its shadow pixel shader's alpha test (C50046F7: t0).
#include "../twattila/rt_capture.hlsli"
#include "./rt_campaign_tree.hlsli"

void main(
  RT_CAMPAIGN_TREE_INPUTS
  out float4 capture_position : SV_Position0,
  out float4 capture_world : TEXCOORD0)
{
  const float4 local = float4(v0.xyz, 1.f);
  float4 row0;
  float4 row1;
  float4 row2;
  CampaignTreeRows(v5, row0, row1, row2);
  capture_world = RtWorldUv(float3(dot(local, row0), dot(local, row1), dot(local, row2)), v1);
  capture_position = 0.f;
}
