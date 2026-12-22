/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A soldier's last frame: which of last frame's records is the same soldier (soldier_lists.cs makes the lists,
// soldier_past.cs looks up; both after the frame's soldiers are drawn). By his number where the plugin's table names him
// (attila64_plugin/soldier_key.h), else by place as RTX Remix finds a draw's instance again (dxvk-remix,
// rtx_draw_call_tracker.cpp:237-360): the same rows, else the nearest record of the same mesh, vertex buffer and material
// that nobody took, within one distance; of equally near ones the nearest pose; no match: new, without a past.
// Three parts differ from Remix [OURS]:
// - who takes a record: the closest that asks, as Remix's second mode (repairCluster :651-801), not the first in draw order.
//   Every instance asks at once here, so there is no order: the rows lie only in the game's instance ring.
// - where a record is looked for: its place moved on by its velocity x the game's time step first, where it stood second.
//   From where it stood alone, soldiers at 12 m/s and 20 frames a second get a wrong record in 10 to 15 % (reach 2.5 m) or
//   lose theirs in 92 % (0.5 m) on three recorded battles; half of them have the next equal soldier 1.5 to 1.8 m away.
// - only a clear answer counts (SoldierFit): a record that is not clearly nearer than the next one gives no past, and the
//   soldier moves with the camera for that frame. The nearest one alone was wrong for 25 to 31 % of the soldiers first seen
//   at 0.6 m a frame, and for up to 25 % where a unit braked as its meshes changed (tw_soldier_past).
// [OURS: Remix has no doubt, and its rule takes a neighbour's record there for up to 87 % of a unit (tw_soldier_past)]
// Where a frame's way is longer than the men stand apart (game speed 3 below 60 fps), one who brakes stands where his neighbour's velocity leads. So a
// record is seen along its whole way, and an answer in doubt (SOLDIER_DOUBT) counts only with most of the draw's block: a
// place that lies on another record's way too, if they are where a velocity puts them (a unit that brakes is not); one on
// the way or near an end, if they have an answer (a unit that turns at once has none). Fast men in ranks 0.8 m apart are
// mostly not known then (5 %), wrong at most 0.3 %; by his number a soldier always is.
// A soldier first seen has no velocity yet: his record holds guesses, the velocities from the nearest records nobody took,
// as a rigid object's does (motion_past.hlsli MOTION_GUESSES), and he is known once one of them leads to one place alone.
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
// Behind them in the same buffer: which kinds last frame had (SoldierKindCell; two may share a cell). For a kind it did not have the searches
// among the same mesh are left out: a frame in which every mesh is new pays for the search under any.
static const uint SOLDIER_KIND_CELLS = 65536u;
static const uint SOLDIER_INDEX_MASK = (1u << SOLDIER_INDEX_BITS) - 1u;

// The guesses' numbers for soldiers (metres x PlacementScale; the others are motion_past.hlsli's) [OURS, on three recorded
// battles]: how near a record of another mesh has to be, and how many times as far off the next one, by step.
static const float SOLDIER_ANY_OWN = 0.04f;
static const float SOLDIER_CLEAR = 2.f;
static const float SOLDIER_CLEAR_NEAR = 3.f;
static const float SOLDIER_CLEAR_ANY = 4.f;
// A way's points in the lists stand this far apart, at most SOLDIER_SPANS of it: what is within 0.25 m of the way has one of
// them within the reach. A longer way is not seen whole: its record is taken where the velocity leads and most go on, or not at all.
static const float SOLDIER_SPAN = 0.85f;
static const uint SOLDIER_SPANS = 3u;
// The same for the records looked for under another mesh: a point in the middle of each span, SOLDIER_ENTRIES at most, which shows what is
// within 0.16 m of its span (SOLDIER_CLEAR_ANY x SOLDIER_ANY_OWN). The shorter reach and its cells are for the price: every soldier of a
// frame may need it, and all meshes are in one list.
static const float SOLDIER_ANY_SPAN = 0.6375f;
static const float SOLDIER_ANY_REACH = 0.4f;
static const float SOLDIER_ANY_CELL = 2.f * SOLDIER_ANY_REACH;
// No soldier comes faster (metres a second of the game's time), so in a battle a guess never does: at high frame rates the next man of a dense
// formation is no candidate. A horse's charge at the game's speed 3, should its clock not follow that button.
static const float SOLDIER_FASTEST = 45.f;

// A record, two frames kept. As drawn (motion_unit_point.vs): rows 0-2, (bone base, ...). Beside it, its state, SOLDIER_STATE_TEXELS:
// (velocity a second of the game's time, soldier and part as the table's `who` (0: no number) | SOLDIER_STOOD | SOLDIER_PLACED),
// then the guesses of one that is not placed, two a texel (SoldierPackGuess). Per block of 64: (mesh key, material key, page
// slot, records in the block | page width << 8); the mesh key covers the index buffer, its offset and range and the
// vertex buffer.
static const uint SOLDIER_STATE_TEXELS = 3u;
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
// In a state's `who`, above every part (plugin: a chariot's 12; 1,024 fit): the soldier stood while the time ran, and the
// velocity (or the guesses) is what he had before; his velocity is known.
static const uint SOLDIER_STOOD = 0x80000000u;
static const uint SOLDIER_PLACED = 0x40000000u;
static const uint SOLDIER_WHO = 0x3FFFFFFFu;

// Who took a record: an instance, or nobody.
static const uint SOLDIER_NOBODY = 0xFFFFFFFFu;

// An entry by place: (place, next + 1 | SOLDIER_SEEN). Entry SOLDIER_ENTRIES x record: where it stood; + 1: where its
// velocity puts it now; the others: between them. One that stands has the first alone; so has one only seen (no velocity
// and no frame in which it stood), which nothing but the same rows may find.
static const uint SOLDIER_ENTRIES = SOLDIER_SPANS + 1u;
static const uint SOLDIER_SEEN = 0x40000000u;
static const uint SOLDIER_NEXT = 0x3FFFFFFFu;

// The counts (soldier_past.cs), the first SOLDIER_COUNTS words of one buffer.
static const uint COUNT_NUMBER = 0u;        // by number, the same mesh
static const uint COUNT_NUMBER_BONES = 1u;  // by number, another mesh with his only bone row
static const uint COUNT_NUMBER_POSE = 2u;   // by number, another mesh, the bone row a sibling's or the nearest pose
static const uint COUNT_SPRITE = 3u;        // by number, no record: the plugin's movement
static const uint COUNT_NEW = 4u;           // the table says he was not drawn last frame: not known
static const uint COUNT_LATE = 5u;          // of those, last frame has a record of his number
static const uint COUNT_SAME = 6u;          // by place: the same rows
static const uint COUNT_AHEAD = 7u;         // by place: where its velocity puts it
static const uint COUNT_STOOD = 8u;         // by place: on the way there, or near either end
static const uint COUNT_SIBLING = 9u;       // another part of him has an answer
static const uint COUNT_ANY = 10u;          // by place, any mesh
static const uint COUNT_NONE = 11u;         // not known
static const uint COUNT_CUT = 12u;          // walks that ended at MOTION_LIST_STEPS
static const uint COUNT_UNNAMED = 13u;      // the table does not name him: to be found by place
static const uint COUNT_PENDING = 14u;      // without an answer after the same mesh's rounds, or without a bone row
static const uint COUNT_MOVED = 15u;        // its rows are not last frame's: 0 in a whole frame is a pause
static const uint COUNT_GUESSED = 16u;      // by place: first seen the frame before, one guess alone leads here
static const uint SOLDIER_COUNTS = 17u;

uint SoldierBlockRecords(uint4 block)
{
  return block.w & 255u;
}

float3 SoldierPlace(uint4 rows[3])
{
  return asfloat(uint3(rows[0].w, rows[1].w, rows[2].w));
}

// Whether a record's soldier halted: he stood while others moved. While nobody moves it may as well be a pause whose clock
// runs on, so what he had before is kept.
bool SoldierHalted(uint4 state)
{
  return (state.w & SOLDIER_STOOD) != 0u && soldier_past_counts[COUNT_MOVED] != 0u;
}

float3 SoldierVelocity(uint4 state)
{
  return SoldierHalted(state) ? 0.f : asfloat(state.xyz);
}

// Whether that velocity is known.
bool SoldierPlaced(uint4 state)
{
  return (state.w & SOLDIER_PLACED) != 0u || SoldierHalted(state);
}

// A guess as two words: halves, and whether there is one.
uint2 SoldierPackGuess(float4 guess)
{
  return uint2(f32tof16(guess.x) | (f32tof16(guess.y) << 16), f32tof16(guess.z) | ((guess.w != 0.f) ? 0x10000u : 0u));
}

float4 SoldierUnpackGuess(uint2 words)
{
  return float4(f16tof32(words.x), f16tof32(words.x >> 16), f16tof32(words.y), (float)(words.y >> 16));
}

// How many spans a way of this length has.
uint SoldierSpans(float way, float span, uint most)
{
  return (uint)clamp(ceil(way / span), 1.f, (float)most);
}

// The kind an instance is looked for among: its mesh key and material (Remix :266-272); a hash of both in MotionCell.
uint SoldierKind(uint4 block)
{
  return block.x ^ (block.y * 2246822519u);
}

uint SoldierKindCell(uint4 block)
{
  return SOLDIER_NUMBER_CELLS + MotionCell((int3)0, SoldierKind(block), SOLDIER_KIND_CELLS - 1u);
}

// A record's bone row as one word: its page slot and first texel (a page has 768 x 512; motion_unit_*.vs round the base
// the same way).
uint SoldierBones(uint4 block, uint bone_base)
{
  return (block.z << 19) | (uint)floor(0.5f + asfloat(bone_base));
}

#endif  // SRC_GAMES_TWATTILA_SOLDIER_PAST_HLSLI_
