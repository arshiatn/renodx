/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Every soldier instance's last frame (soldier_past.hlsli has the rule and what is not Remix's), in this order:
//   lists NUMBER, NAME, lists ARGUMENTS; for those the table does not name: lists PLACE, SAME, AHEAD, CLAIM, STOOD, CLAIM,
//   PLACED; lists ARGUMENTS; for those still without an answer: JOIN (every block of the frame so far), lists FREE, ANY,
//   CLAIM, JOIN_ANY, LAST. The cells by place are emptied before PLACE and before FREE, the siblings' before JOIN.
// An ask is settled by the dispatch after its CLAIM. One round of claims a step: the loser of a record is another soldier
// than the one it belongs to, so it goes on to the next step.
#include "./soldier_past.hlsli"

StructuredBuffer<SoldierKeySlot> soldier_keys : register(t5);
Buffer<float4> soldier_moves : register(t6);  // plugin_block.h SoldierMove: his last place - this one, 1: drawn last frame
Buffer<uint> soldier_cells : register(t7);
Buffer<uint4> soldier_entries : register(t8);
Buffer<uint> soldier_number_cells : register(t9);
Buffer<uint4> soldier_numbers : register(t10);
Texture2DArray<float4> soldier_pages : register(t11);  // the bone pages of this frame and the last, by slot

RWBuffer<uint> soldier_taken_by : register(u0);  // a past record's taker, the least instance of the nearest
RWBuffer<uint> soldier_least : register(u1);     // the least distance (its bits) it was asked for at
// Two an instance: the record + 1 it asks for and its distance; for one that only waits for a bone row, its `who`.
RWBuffer<uint> soldier_asks : register(u2);
// Two an instance, the answer: the record + 1 whose rows are its last ones (0: not known; SOLDIER_MOVED | index: this
// frame's rows moved by soldier_moves), and the record + 1 whose bone row it had (0: this frame's).
RWBuffer<uint> soldier_pasts : register(u3);
RWBuffer<uint4> soldier_states : register(u4);
RWBuffer<uint> soldier_counts : register(u5);
RWBuffer<uint> soldier_sibling_cells : register(u6);
RWBuffer<uint> soldier_sibling_next : register(u7);

static const uint PAST_NAME = 0u;
static const uint PAST_SAME = 1u;
static const uint PAST_AHEAD = 2u;
static const uint PAST_CLAIM = 3u;
static const uint PAST_STOOD = 4u;
static const uint PAST_PLACED = 5u;
static const uint PAST_JOIN = 6u;
static const uint PAST_ANY = 7u;
static const uint PAST_JOIN_ANY = 8u;
static const uint PAST_LAST = 9u;

static const uint SOLDIER_OPEN = 0xFFFFFFFFu;  // no answer yet (either word)
static const uint SOLDIER_MOVED = 0x80000000u;

// The bones a pose is the average of (Remix averages all of a draw's, rtx_draw_call_tracker.cpp:377-389) [OURS: a record
// does not know how many bones its skeleton has, and what follows them in the page is another soldier's].
static const uint SOLDIER_POSE_BONES = 4u;

groupshared uint group_counts[SOLDIER_COUNTS];

void Count(uint count)
{
  InterlockedAdd(group_counts[count], 1u);
}

void ReadRows(uint id, out uint4 rows[3])
{
  rows[0] = soldier_records[id * 4u];
  rows[1] = soldier_records[id * 4u + 1u];
  rows[2] = soldier_records[id * 4u + 2u];
}

void ReadPastRows(uint record, out uint4 rows[3])
{
  rows[0] = soldier_past_records[record * 4u];
  rows[1] = soldier_past_records[record * 4u + 1u];
  rows[2] = soldier_past_records[record * 4u + 2u];
}

bool SameBits(uint4 a[3], uint4 b[3])
{
  return all(a[0] == b[0]) && all(a[1] == b[1]) && all(a[2] == b[2]);
}

// The average of a bone row's first bones, turned by the instance's rows: Remix's pose (centre, axes), a row each. Its
// centre is the origin's, not the box's (a record has no box), and counts from the instance's place: a record is
// compared where it is looked for, not where it stood.
void ReadPose(uint4 rows[3], uint4 block, uint bone_base, out float4 pose[3])
{
  const uint width = block.w >> 8;
  const uint first = (uint)floor(0.5f + asfloat(bone_base));
  float4 bones[3] = {(float4)0.f, (float4)0.f, (float4)0.f};
  for (uint texel = 0u; texel < SOLDIER_POSE_BONES * 3u; ++texel) {
    const uint at = first + texel;
    bones[texel % 3u] += soldier_pages.Load(int4(at % width, at / width, block.z, 0)) / (float)SOLDIER_POSE_BONES;
  }
  for (uint row = 0u; row < 3u; ++row) {
    const float4 world = asfloat(rows[row]);
    pose[row] = world.x * bones[0] + world.y * bones[1] + world.z * bones[2];
  }
}

// How far a past record's pose is from `pose` (Remix rtx_types.h Pose::rank): the centres, then the axes.
float2 PoseRank(uint record, float4 pose[3])
{
  uint4 rows[3];
  float4 other[3];
  ReadPastRows(record, rows);
  ReadPose(rows, soldier_past_blocks[record / SOLDIER_BLOCK], soldier_past_records[record * 4u + 3u].x, other);
  float2 rank = 0.f;
  for (uint row = 0u; row < 3u; ++row) {
    const float4 apart = pose[row] - other[row];
    rank += float2(apart.w * apart.w, dot(apart.xyz, apart.xyz));
  }
  return rank;
}

// Whether a rank (then the lower record) comes before another.
bool RanksBefore(float2 rank, uint record, float2 other, uint other_record)
{
  if (rank.x != other.x) return rank.x < other.x;
  if (rank.y != other.y) return rank.y < other.y;
  return record < other_record;
}

uint PastBones(uint record)
{
  return SoldierBones(soldier_past_blocks[record / SOLDIER_BLOCK], soldier_past_records[record * 4u + 3u].x);
}

// The record + 1 nearest to the instance for one step (0: none), and how far it was from where it was looked for. Of
// those within MOTION_TIE of the nearest the nearest pose wins (Remix :275-281); a second walk, only where their bone
// rows differ.
uint NearestRecord(uint step, uint id, uint4 rows[3], uint4 block, out float from)
{
  const float scale = PlacementScale(soldier_campaign);
  const float size = SOLDIER_CELL * scale;
  const float reach = PLACEMENT_REACH * scale;
  const float tie = MOTION_TIE * scale;
  const float3 place = SoldierPlace(rows);
  const bool same = step == PAST_SAME;
  const bool stood = same || step == PAST_STOOD;
  const uint kind = (step == PAST_ANY) ? 0u : SoldierKind(block);
  const int3 low = int3(floor(same ? (place / size) : (place / size - 0.5f)));
  uint nearest = 0u;
  from = reach;
  if (!MotionPlaceUsable(place, size)) return 0u;
  float4 pose[3] = {(float4)0.f, (float4)0.f, (float4)0.f};
  float2 least_rank = 0.f;
  float within = reach;
  bool ties = false;
  [loop]
  for (uint walk = 0u; walk < 2u; ++walk) {
    [loop]
    for (uint corner = 0u; corner < (same ? 1u : 8u); ++corner) {
      uint next = soldier_cells[MotionCell(low + int3(corner & 1u, (corner >> 1) & 1u, corner >> 2), kind, soldier_last_cell)];
      uint steps = 0u;
      [loop]
      while (next != 0u && steps < MOTION_LIST_STEPS) {
        ++steps;
        const uint entry = next - 1u;
        const uint4 at = soldier_entries[entry];
        next = at.w & ~SOLDIER_STANDS;
        if (stood ? ((entry & 1u) != 0u) : ((entry & 1u) == 0u && (at.w & SOLDIER_STANDS) == 0u)) continue;
        const float apart = distance(asfloat(at.xyz), place);
        if (apart >= within) continue;
        const uint record = entry >> 1;
        [branch]
        if (same) {
          uint4 past_rows[3];
          ReadPastRows(record, past_rows);
          if (!SameBits(past_rows, rows)) continue;
        } else if (soldier_taken_by[record] != SOLDIER_NOBODY) {
          continue;
        }
        if (step != PAST_ANY && any(soldier_past_blocks[record / SOLDIER_BLOCK].xy != block.xy)) continue;
        [branch]
        if (walk == 0u) {
          // The parts of one soldier share his bone row: between them there is no nearer pose, the first record goes.
          const bool close = nearest != 0u && abs(from - apart) < tie;
          const bool other_pose = close && PastBones(record) != PastBones(nearest - 1u);
          if (nearest == 0u || apart < from) {
            ties = close && (ties || other_pose);
            nearest = record + 1u;
            from = apart;
            within = min(reach, apart + tie);
          } else {
            ties = ties || other_pose;
            nearest = (apart == from) ? min(nearest, record + 1u) : nearest;
          }
        } else {
          const float2 rank = PoseRank(record, pose);
          if (nearest == 0u || RanksBefore(rank, record, least_rank, nearest - 1u)) {
            nearest = record + 1u;
            from = apart;
            least_rank = rank;
          }
        }
      }
      if (next != 0u) motion_walk_cut = true;
    }
    if (!ties) break;
    ties = false;
    nearest = 0u;
    ReadPose(rows, block, soldier_records[id * 4u + 3u].x, pose);
  }
  return nearest;
}

// An instance's answer, and its record's state for the next frame: the velocity, kept where the time stood and, until the
// whole frame is known (SoldierVelocity), where the soldier did; and his number, only where the table names him: one found
// by place may be another, and by number none may be wrong.
void Answer(uint id, uint2 past, uint4 rows[3], uint who)
{
  float3 velocity = 0.f;
  bool stood = false;
  bool moved = false;
  if (past.x != 0u) {
    [branch]
    if ((past.x & SOLDIER_MOVED) != 0u) {
      const float3 move = soldier_moves[past.x & ~SOLDIER_MOVED].xyz;
      moved = any(move != 0.f);
      if (soldier_time_step > 0.f) {
        velocity = -move / soldier_time_step;
      }
    } else {
      const uint4 state = soldier_past_states[past.x - 1u];
      uint4 past_rows[3];
      ReadPastRows(past.x - 1u, past_rows);
      moved = !SameBits(past_rows, rows);
      velocity = SoldierVelocity(state);
      if (soldier_time_step > 0.f) {
        stood = !moved;
        if (moved) {
          velocity = (SoldierPlace(rows) - SoldierPlace(past_rows)) / soldier_time_step;
        }
      }
    }
  }
  soldier_pasts[id * 2u] = past.x;
  soldier_pasts[id * 2u + 1u] = past.y;
  soldier_states[id] = uint4(asuint(velocity), who | (stood ? SOLDIER_STOOD : 0u));
  if (moved) Count(COUNT_MOVED);
}

// Last frame's record of the soldier the table names (all his parts and meshes are in one list): the same mesh's; else
// any for the rows, and its bone row if he had only one.
void AnswerByNumber(uint id, uint4 rows[3], uint4 block, uint who)
{
  const uint index = (who & SOLDIER_INDEX_MASK) - 1u;
  const bool drawn = index < soldier_move_count && soldier_moves[index].w != 0.f;
  uint same = SOLDIER_NOBODY;
  uint other = SOLDIER_NOBODY;
  uint bones = 0u;
  bool one_row = true;
  uint next = soldier_number_cells[(who & SOLDIER_INDEX_MASK) & (SOLDIER_NUMBER_CELLS - 1u)];
  uint steps = 0u;
  [loop]
  while (next != 0u && steps < MOTION_LIST_STEPS) {
    ++steps;
    const uint record = next - 1u;
    const uint4 number = soldier_numbers[record];
    next = number.w;
    if (number.x != who) continue;
    if (number.y == block.x) {
      same = min(same, record);
    }
    one_row = one_row && (other == SOLDIER_NOBODY || number.z == bones);
    bones = number.z;
    other = min(other, record);
  }
  if (next != 0u) motion_walk_cut = true;
  if (!drawn) {
    Count(COUNT_NEW);
    if (other != SOLDIER_NOBODY) Count(COUNT_LATE);
    Answer(id, 0u, rows, who);
    return;
  }
  if (other == SOLDIER_NOBODY) {
    Count(COUNT_SPRITE);
    Answer(id, uint2(SOLDIER_MOVED | index, 0u), rows, who);
    return;
  }
  const uint record = (same != SOLDIER_NOBODY) ? same : other;
  uint ignored;
  InterlockedMin(soldier_taken_by[record], id, ignored);
  if (same != SOLDIER_NOBODY || one_row) {
    Count((same != SOLDIER_NOBODY) ? COUNT_NUMBER : COUNT_NUMBER_BONES);
    Answer(id, record + 1u, rows, who);
  } else {
    Count(COUNT_PENDING);
    soldier_asks[id * 2u] = who;
    Answer(id, uint2(record + 1u, SOLDIER_OPEN), rows, who);
  }
}

// The bone row, of all those the soldier had last frame, with the pose nearest the instance's.
uint NearestBones(uint id, uint4 rows[3], uint4 block, uint who)
{
  float4 pose[3];
  ReadPose(rows, block, soldier_records[id * 4u + 3u].x, pose);
  uint nearest = 0u;
  float2 least_rank = 0.f;
  uint next = soldier_number_cells[(who & SOLDIER_INDEX_MASK) & (SOLDIER_NUMBER_CELLS - 1u)];
  [loop]
  for (uint steps = 0u; next != 0u && steps < MOTION_LIST_STEPS; ++steps) {
    const uint record = next - 1u;
    const uint4 number = soldier_numbers[record];
    next = number.w;
    if (number.x != who) continue;
    const float2 rank = PoseRank(record, pose);
    if (nearest == 0u || RanksBefore(rank, record, least_rank, nearest - 1u)) {
      nearest = record + 1u;
      least_rank = rank;
    }
  }
  return nearest;
}

uint SiblingCell(uint4 rows[3], uint bones)
{
  return MotionCell(asint(uint3(rows[0].w, rows[1].w, rows[2].w)), bones, soldier_last_sibling_cell);
}

// The answer of another part drawn with the same rows and bone row, of the first such instance; x 0: none has one.
uint2 SiblingPast(uint4 rows[3], uint bones)
{
  uint first = SOLDIER_NOBODY;
  uint next = soldier_sibling_cells[SiblingCell(rows, bones)];
  [loop]
  for (uint steps = 0u; next != 0u && steps < MOTION_LIST_STEPS; ++steps) {
    const uint sibling = next - 1u;
    next = soldier_sibling_next[sibling];
    uint4 sibling_rows[3];
    ReadRows(sibling, sibling_rows);
    if (sibling < first && SameBits(sibling_rows, rows)
        && SoldierBones(soldier_blocks[sibling / SOLDIER_BLOCK], soldier_records[sibling * 4u + 3u].x) == bones) {
      first = sibling;
    }
  }
  if (next != 0u) motion_walk_cut = true;
  if (first == SOLDIER_NOBODY) return 0u;
  return uint2(soldier_pasts[first * 2u], soldier_pasts[first * 2u + 1u]);
}

// Settles the last step's ask: the record is the instance's that took it, and its twin's (the same mesh drawn again with
// the same rows, Remix :237-258).
bool Settled(uint id, uint4 rows[3], uint4 block, uint count)
{
  const uint asked = soldier_asks[id * 2u];
  if (asked == 0u) return false;
  const uint taker = soldier_taken_by[asked - 1u];
  bool wins = taker == id;
  [branch]
  if (!wins && all(soldier_blocks[taker / SOLDIER_BLOCK].xy == block.xy)) {
    uint4 taker_rows[3];
    ReadRows(taker, taker_rows);
    wins = SameBits(taker_rows, rows);
  }
  if (wins) {
    Count(count);
    Answer(id, asked, rows, 0u);
  }
  return wins;
}

void Ask(uint step, uint id, uint4 rows[3], uint4 block)
{
  float from;
  const uint record = NearestRecord(step, id, rows, block, from);
  soldier_asks[id * 2u] = record;
  soldier_asks[id * 2u + 1u] = asuint(from);
  if (record != 0u) {
    uint ignored;
    InterlockedMin(soldier_least[record - 1u], asuint(from), ignored);
  }
}

void Find(uint id, uint4 block)
{
  uint ignored;
  [branch]
  if (soldier_phase == PAST_CLAIM) {
    const uint asked = soldier_asks[id * 2u];
    if (soldier_pasts[id * 2u] == SOLDIER_OPEN && asked != 0u && soldier_least[asked - 1u] == soldier_asks[id * 2u + 1u]) {
      InterlockedMin(soldier_taken_by[asked - 1u], id, ignored);
    }
    return;
  }

  uint4 rows[3];
  [branch]
  if (soldier_phase == PAST_NAME) {
    ReadRows(id, rows);
    uint who = 0u;
    if (soldier_key_slots != 0u) {
      uint words[12];
      for (uint word = 0u; word < 12u; ++word) {
        words[word] = SoldierKeyWord(rows[word / 4u][word % 4u]);
      }
      who = SoldierFind(soldier_keys, soldier_key_slots, soldier_key_frame, SoldierKeyOf(words));
    }
    if (soldier_past_block_count == 0u) {
      Count(COUNT_NONE);
      Answer(id, 0u, rows, who);
    } else if (who != 0u) {
      AnswerByNumber(id, rows, block, who);
    } else {
      Count(COUNT_UNNAMED);
      soldier_pasts[id * 2u] = SOLDIER_OPEN;
      soldier_pasts[id * 2u + 1u] = SOLDIER_OPEN;
    }
    return;
  }

  const uint2 past = uint2(soldier_pasts[id * 2u], soldier_pasts[id * 2u + 1u]);
  const bool open = past.x == SOLDIER_OPEN;
  const bool bones_open = !open && past.y == SOLDIER_OPEN;
  const uint bones = SoldierBones(block, soldier_records[id * 4u + 3u].x);

  [branch]
  if (soldier_phase == PAST_JOIN) {
    if (past.x != 0u && !open && !bones_open) {
      ReadRows(id, rows);
      InterlockedExchange(soldier_sibling_cells[SiblingCell(rows, bones)], id + 1u, soldier_sibling_next[id]);
    }
    return;
  }
  if (!open && !bones_open) return;
  ReadRows(id, rows);

  [branch]
  if (soldier_phase == PAST_ANY || soldier_phase == PAST_LAST) {
    const uint who = open ? 0u : soldier_asks[id * 2u];
    const uint2 sibling = SiblingPast(rows, bones);
    if (sibling.x != 0u) {
      Count(open ? COUNT_SIBLING : COUNT_NUMBER_POSE);
      Answer(id, uint2(open ? sibling.x : past.x, sibling.y), rows, who);
    } else if (bones_open) {
      Count(COUNT_NUMBER_POSE);
      Answer(id, uint2(past.x, NearestBones(id, rows, block, who)), rows, who);
    } else if (soldier_phase == PAST_ANY) {
      Ask(PAST_ANY, id, rows, block);
    } else {
      Count(COUNT_NONE);
      Answer(id, 0u, rows, 0u);
    }
    return;
  }

  if (!open) return;
  if (soldier_phase == PAST_SAME) {
    float from;
    const uint record = NearestRecord(PAST_SAME, id, rows, block, from);
    if (record != 0u) {
      InterlockedMin(soldier_taken_by[record - 1u], id, ignored);
      Count(COUNT_SAME);
      Answer(id, record, rows, 0u);
    }
  } else if (soldier_phase == PAST_AHEAD) {
    Ask(PAST_AHEAD, id, rows, block);
  } else if (soldier_phase == PAST_STOOD) {
    if (!Settled(id, rows, block, COUNT_AHEAD)) {
      Ask(PAST_STOOD, id, rows, block);
    }
  } else if (soldier_phase == PAST_PLACED) {
    if (!Settled(id, rows, block, COUNT_STOOD)) {
      Count(COUNT_PENDING);
    }
  } else if (Settled(id, rows, block, COUNT_ANY)) {
    InterlockedExchange(soldier_sibling_cells[SiblingCell(rows, bones)], id + 1u, soldier_sibling_next[id]);
  }
}

[numthreads(64, 1, 1)]
void main(uint in_block : SV_GroupIndex, uint3 group : SV_GroupID)
{
  if (in_block < SOLDIER_COUNTS) group_counts[in_block] = 0u;
  GroupMemoryBarrierWithGroupSync();
  const uint block_index = soldier_first_block + group.x;
  const uint4 block = soldier_blocks[block_index];
  if (in_block < SoldierBlockRecords(block)) {
    Find(block_index * SOLDIER_BLOCK + in_block, block);
    if (motion_walk_cut) Count(COUNT_CUT);
  }
  GroupMemoryBarrierWithGroupSync();
  if (in_block < SOLDIER_COUNTS && group_counts[in_block] != 0u) {
    uint ignored;
    InterlockedAdd(soldier_counts[in_block], group_counts[in_block], ignored);
  }
}
