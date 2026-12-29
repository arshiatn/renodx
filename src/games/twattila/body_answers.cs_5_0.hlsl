/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Which body of last frame's is which of this one's, for the ray-traced scene in the helper (object_motion.hpp WriteBodies; the layout:
// dlaa_helper/rt_body_map.h BODY_ANSWERS_*): the soldiers' look-up (soldier_past.cs) by this frame's record, the rigid things' claims
// (motion_past.cs, its phase CLAIM) by last frame's.
// src: spec:dxvk-remix@a437ee8:src/dxvk/rtx_render/rtx_accel_manager.cpp:2233-2297 (its table of surfaces, last frame's -> this one's, for the paths that are kept).
#include "./dlaa_helper/rt_body_map.h"
#include "./soldier_past.hlsli"

Buffer<uint> body_soldier_pasts : register(t5);  // soldier_past.cs soldier_pasts, two words a record
Buffer<uint> body_rigid_claims : register(t6);   // motion_past.cs motion_claims, a word a record of last frame's
RWTexture2D<uint> body_answers : register(u0);

cbuffer body_answers_frame : register(b1)
{
  uint body_blocks;      // this frame's blocks of soldiers that were looked up: a later one holds another frame's answers
  uint body_rigid_last;  // last frame's rigid records with a claim
  uint2 body_unused;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  const uint record = id.y * BODY_ANSWERS_WIDTH + id.x;
  if (id.y < BODY_ANSWERS_RIGID_ROW) {
    // A draw that could not be read takes records too: its blocks count none, and what stands there is older.
    const uint block = record / SOLDIER_BLOCK;
    const bool asked = block < body_blocks && record % SOLDIER_BLOCK < SoldierBlockRecords(soldier_blocks[block]);
    body_answers[id.xy] = asked ? body_soldier_pasts[record * 2u] : 0u;
    return;
  }
  const uint last = record - BODY_ANSWERS_RIGID_ROW * BODY_ANSWERS_WIDTH;
  body_answers[id.xy] = (last < body_rigid_last) ? body_rigid_claims[last] : 0xFFFFFFFFu;
}
