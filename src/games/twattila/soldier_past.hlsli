/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A soldier's last frame: which of last frame's records is the same soldier (soldier_lists.cs makes the lists,
// soldier_past.cs looks up; both after the frame's soldiers are drawn). By his number where the plugin's table names him
// (attila64_plugin/soldier_key.h), else by place as RTX Remix finds a draw's instance again (dxvk-remix,
// rtx_draw_call_tracker.cpp:237-360): the same rows, else the nearest record of the same mesh, vertex buffer and material
// that nobody took, within one distance; of equally near ones the nearest pose; no match: new, without a past.
// Two parts differ from Remix [OURS]:
// - who takes a record: the closest that asks, as Remix's second mode (repairCluster :651-801), not the first in draw order.
//   Every instance asks at once here, so there is no order: the rows lie only in the game's instance ring.
// - where a record is looked for: its place moved on by its velocity x the game's time step first, where it stood second.
//   From where it stood alone, soldiers at 12 m/s and 20 frames a second get a wrong record in 10 to 15 % (reach 2.5 m) or
//   lose theirs in 92 % (0.5 m) on three recorded battles; half of them have the next equal soldier 1.5 to 1.8 m away.
#ifndef SRC_GAMES_TWATTILA_SOLDIER_PAST_HLSLI_
#define SRC_GAMES_TWATTILA_SOLDIER_PAST_HLSLI_

#include "./attila64_plugin/soldier_key.h"
#include "./motion_past.hlsli"

// A draw's records start at a multiple of this, so one entry of the table of blocks says what a group of threads needs.
static const uint SOLDIER_BLOCK = 64u;
// The cells of the lists by place: twice the reach, so the 8 cells round a place hold everything within it (Remix
// :261 and util_spatial_map.h getNearestData).
static const float SOLDIER_CELL = 2.f * PLACEMENT_REACH;
// The lists by number: a cell a soldier (plugin_block.h SOLDIER_COUNT_MAX), all his parts and meshes in one list.
static const uint SOLDIER_NUMBER_CELLS = 131072u;
static const uint SOLDIER_INDEX_MASK = (1u << SOLDIER_INDEX_BITS) - 1u;

// A record, two frames kept. As drawn (motion_unit_point.vs): rows 0-2, (bone base, ...). Beside it, its state:
// (velocity a second of the game's time, soldier and part as the table's `who` | SOLDIER_STOOD, 0: no number). Per block of 64: (mesh key, material key, page
// slot, records in the block | page width << 8); the mesh key covers the index buffer, its offset and range and the
// vertex buffer.
Buffer<uint4> soldier_records : register(t0);
Buffer<uint4> soldier_blocks : register(t1);
Buffer<uint4> soldier_past_records : register(t2);
Buffer<uint4> soldier_past_blocks : register(t3);
Buffer<uint4> soldier_past_states : register(t4);

cbuffer soldier_past_frame : register(b0)
{
  uint soldier_phase;
  uint soldier_block_count;
  uint soldier_past_block_count;  // 0: no last frame (the first one, a camera cut)
  uint soldier_last_cell;         // the cells by place - 1; a power of two of cells
  float soldier_time_step;        // this frame's time_in_sec - last frame's, at least 0
  uint soldier_campaign;          // PlacementScale
  uint soldier_key_slots;         // 0: no table this frame
  uint soldier_key_frame;
  uint soldier_move_count;
  uint soldier_last_sibling_cell;  // the cells of this frame's rows - 1; a power of two of cells
  // A frame may be looked up in parts (soldiers drawn after its first reader): the first block of this one. What an
  // earlier part took stays taken: the claims, the counts and the lists by number are made in the frame's first part only.
  uint soldier_first_block;
  uint soldier_unused;
}

// Last frame's counts (COUNT_...).
Buffer<uint> soldier_past_counts : register(t12);
// In a state's `who`, above every part (plugin: a chariot's 12): the soldier stood while the time ran, and the velocity is
// the one he had before.
static const uint SOLDIER_STOOD = 0x80000000u;

// Who took a record: an instance, or nobody.
static const uint SOLDIER_NOBODY = 0xFFFFFFFFu;

// An entry by place: (place, next + 1 | SOLDIER_STANDS). Entry 2 x record: where it stood; + 1: where its velocity puts
// it now. One that stands has the first alone, which counts as both.
static const uint SOLDIER_STANDS = 0x80000000u;

// The counts (soldier_past.cs), the first SOLDIER_COUNTS words of one buffer.
static const uint COUNT_NUMBER = 0u;        // by number, the same mesh
static const uint COUNT_NUMBER_BONES = 1u;  // by number, another mesh with his only bone row
static const uint COUNT_NUMBER_POSE = 2u;   // by number, another mesh, the bone row a sibling's or the nearest pose
static const uint COUNT_SPRITE = 3u;        // by number, no record: the plugin's movement
static const uint COUNT_NEW = 4u;           // the table says he was not drawn last frame: not known
static const uint COUNT_LATE = 5u;          // of those, last frame has a record of his number
static const uint COUNT_SAME = 6u;          // by place: the same rows
static const uint COUNT_AHEAD = 7u;         // by place: where its velocity puts it
static const uint COUNT_STOOD = 8u;         // by place: where it stood
static const uint COUNT_SIBLING = 9u;       // another part of him has an answer
static const uint COUNT_ANY = 10u;          // by place, any mesh
static const uint COUNT_NONE = 11u;         // not known
static const uint COUNT_CUT = 12u;          // walks that ended at MOTION_LIST_STEPS
static const uint COUNT_UNNAMED = 13u;      // the table does not name him: to be found by place
static const uint COUNT_PENDING = 14u;      // without an answer after the same mesh's rounds, or without a bone row
static const uint COUNT_MOVED = 15u;        // its rows are not last frame's: 0 in a whole frame is a pause
static const uint SOLDIER_COUNTS = 16u;

uint SoldierBlockRecords(uint4 block)
{
  return block.w & 255u;
}

float3 SoldierPlace(uint4 rows[3])
{
  return asfloat(uint3(rows[0].w, rows[1].w, rows[2].w));
}

// A record's velocity: one that stood keeps the one before only while nobody moves (a pause whose clock runs on). Where
// others moved it was a halt, and it is looked for where it stands.
float3 SoldierVelocity(uint4 state)
{
  return ((state.w & SOLDIER_STOOD) != 0u && soldier_past_counts[COUNT_MOVED] != 0u) ? 0.f : asfloat(state.xyz);
}

// The kind an instance is looked for among: its mesh key and material (Remix :266-272); a hash of both in MotionCell.
uint SoldierKind(uint4 block)
{
  return block.x ^ (block.y * 2246822519u);
}

// A record's bone row as one word: its page slot and first texel (a page has 768 x 512; motion_unit_*.vs round the base
// the same way).
uint SoldierBones(uint4 block, uint bone_base)
{
  return (block.z << 19) | (uint)floor(0.5f + asfloat(bone_base));
}

#endif  // SRC_GAMES_TWATTILA_SOLDIER_PAST_HLSLI_
