/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Shogun 2 ray tracing: a placed campaign tree draw's instances, one record each, those whose origin is in the main view left out (as
// rt_rows_cascade_rigid: the main pass has them).
#include "../twwarhammer3/rt_cascade.hlsli"
#include "./rt_campaign_tree.hlsli"

void main(
  RT_CAMPAIGN_TREE_INPUTS
  out float4 row0 : TEXCOORD0,
  out float4 row1 : TEXCOORD1,
  out float4 row2 : TEXCOORD2,
  out float4 record : TEXCOORD3)
{
  CampaignTreeRows(v5, row0, row1, row2);
  LeaveOutInView(row0, row1, row2);
  record = 0.f;
}
