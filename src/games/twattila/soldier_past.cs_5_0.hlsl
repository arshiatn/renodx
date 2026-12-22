/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Every soldier instance's last frame (soldier_past.hlsli has the rule and what is not Remix's), in this order:
//   lists NUMBER, NAME, lists ARGUMENTS; for those the table does not name: lists PLACE, SAME, AHEAD, CLAIM, STOOD, CLAIM,
//   PLACED; lists ARGUMENTS; for those still without an answer: lists WIDE, GUESS, CLAIM, GUESSED, JOIN (every block of the
//   frame so far), lists FREE, ANY, CLAIM, JOIN_ANY, LAST. The cells by place are emptied before PLACE, WIDE and FREE, the
//   siblings' before JOIN.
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
RWBuffer<uint> soldier_least : register(u1);     // the least distance (its bits) it was asked for at | SOLDIER_CONTESTED
// Two an instance: the record + 1 it asks for (SOLDIER_STEADY, SOLDIER_DOUBT) and its distance, AskFor's; for one that only
// waits for a bone row, its `who`.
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
static const uint PAST_GUESS = 10u;
static const uint PAST_GUESSED = 11u;

static const uint SOLDIER_OPEN = 0xFFFFFFFFu;  // no answer yet (either word)
static const uint SOLDIER_MOVED = 0x80000000u;
static const float MOTION_FAR = 1e30f;  // no record
// An ask: the instance is where a record's velocity (or a guess, of several too) puts it; the ask counts only if most of
// its block are too, or, without the first, if most of them ask for a record at all.
static const uint SOLDIER_STEADY = 0x80000000u;
static const uint SOLDIER_DOUBT = 0x40000000u;
static const uint SOLDIER_ASKED = 0x3FFFFFFFu;
// Another instance asked for the record too, from further off. Without a velocity that leads to the nearest nobody gets it: he may
// be one whose own record has no velocity yet, so he does not see it, and the other one the soldier who slowed down or sped up.
static const uint SOLDIER_CONTESTED = 0x80000000u;

// The bones a pose is the average of (Remix averages all of a draw's, rtx_draw_call_tracker.cpp:377-389) [OURS: a record
// does not know how many bones its skeleton has, and what follows them in the page is another soldier's].
static const uint SOLDIER_POSE_BONES = 4u;

groupshared uint group_counts[SOLDIER_COUNTS];
// PAST_CLAIM: the block's instances looked for by place, those that stood left out: SOLDIER_STEADY, with a record, all.
groupshared uint group_steady;
groupshared uint group_asked;
groupshared uint group_moving;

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

// The nearest record of one way to measure, and how far the next one is that stood somewhere else: only where that is a
// good deal further is the nearest clearly the soldier's own.
struct SoldierFit
{
  uint record;  // + 1, 0: none
  float from;
  float next;
  float3 place;     // where the record stood
  uint bones;       // its PastBones
  bool other_pose;  // another record stood there too, with another bone row
};

SoldierFit NoFit()
{
  SoldierFit fit;
  fit.record = 0u;
  fit.from = MOTION_FAR;
  fit.next = MOTION_FAR;
  fit.place = 0.f;
  fit.bones = 0u;
  fit.other_pose = false;
  return fit;
}

void Offer(uint record, float3 place, uint bones, float from, float tie, inout SoldierFit fit)
{
  if (fit.record == record + 1u) return;
  const bool twin = fit.record != 0u && distance(place, fit.place) < tie;
  if (twin && bones != fit.bones) {
    fit.other_pose = true;
  }
  if (fit.record == 0u || from < fit.from || (from == fit.from && record + 1u < fit.record)) {
    if (!twin) {
      fit.next = fit.from;
      fit.other_pose = false;
    }
    fit.record = record + 1u;
    fit.from = from;
    fit.place = place;
    fit.bones = bones;
  } else if (!twin) {
    fit.next = min(fit.next, from);
  }
}

bool Clear(SoldierFit fit, float limit, float times, float tie)
{
  return fit.record != 0u && fit.from < limit && fit.next >= max(times * fit.from, tie);
}

// Whether the lists show all of its way.
bool SeenWhole(SoldierFit fit, float scale)
{
  const float3 velocity = (fit.record != 0u) ? SoldierVelocity(soldier_past_states[(fit.record - 1u) * SOLDIER_STATE_TEXELS]) : 0.f;
  return length(velocity) * soldier_time_step <= SOLDIER_SPAN * (float)SOLDIER_SPANS * scale;
}

// The distance of the nearest record's way that stood somewhere else than `fit`'s.
float OtherWay(SoldierFit fit, SoldierFit way_fit, float tie)
{
  return (distance(fit.place, way_fit.place) < tie) ? way_fit.next : way_fit.from;
}

// The ask for the record that is clearly the instance's for one step (0: none), and how far it was from where it was looked
// for: its velocity's place (a steady step); else the way there, which one who slows down has not finished; else either end.
// Of several that stood at one place the nearest pose (Remix :275-281), by a second walk.
uint NearestRecord(uint step, uint id, uint4 rows[3], uint4 block, out float from)
{
  const float scale = PlacementScale(soldier_campaign);
  const float tie = MOTION_TIE * scale;
  const float3 place = SoldierPlace(rows);
  const bool same = step == PAST_SAME;
  const bool any_mesh = step == PAST_ANY;
  const float size = (any_mesh ? SOLDIER_ANY_CELL : SOLDIER_CELL) * scale;
  const float own = (any_mesh ? SOLDIER_ANY_OWN : MOTION_OWN) * scale;
  const float clear = any_mesh ? SOLDIER_CLEAR_ANY : SOLDIER_CLEAR;
  const float reach = (any_mesh ? SOLDIER_ANY_REACH : PLACEMENT_REACH) * scale;
  const uint kind = any_mesh ? 0u : SoldierKind(block);
  const int3 low = int3(floor(same ? (place / size) : (place / size - 0.5f)));
  from = reach;
  if (!MotionPlaceUsable(place, size)) return 0u;
  SoldierFit ahead_fit = NoFit();
  SoldierFit way_fit = NoFit();
  SoldierFit near_fit = NoFit();
  SoldierFit nearest = NoFit();
  float4 pose[3] = {(float4)0.f, (float4)0.f, (float4)0.f};
  float2 least_rank = 0.f;
  uint flags = 0u;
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
        next = at.w & SOLDIER_NEXT;
        if (same ? ((entry % SOLDIER_ENTRIES) != 0u) : ((at.w & SOLDIER_SEEN) != 0u)) continue;
        if (distance(asfloat(at.xyz), place) >= reach) continue;
        const uint record = entry / SOLDIER_ENTRIES;
        // In the first walk; the second asks after the rows.
        if (walk == 0u && !same && soldier_taken_by[record] != SOLDIER_NOBODY) continue;
        if (!any_mesh && any(soldier_past_blocks[record / SOLDIER_BLOCK].xy != block.xy)) continue;
        const uint4 state = soldier_past_states[record * SOLDIER_STATE_TEXELS];
        const float3 way = SoldierVelocity(state) * soldier_time_step;
        const float squared = dot(way, way);
        if (any_mesh) {
          // Too far beside the way to matter: the most of a crowd's, told from the point alone.
          const float3 off = place - asfloat(at.xyz);
          const float along = dot(off, way);
          if (dot(off, off) * squared - along * along >= clear * clear * own * own * squared && squared > 0.f) continue;
        }
        uint4 past_rows[3];
        ReadPastRows(record, past_rows);
        const float3 past_place = SoldierPlace(past_rows);
        [branch]
        if (walk != 0u) {
          if (distance(past_place, nearest.place) >= tie || (same ? !SameBits(past_rows, rows) : (soldier_taken_by[record] != SOLDIER_NOBODY))) continue;
          const float2 rank = PoseRank(record, pose);
          if (nearest.record == 0u || RanksBefore(rank, record, least_rank, nearest.record - 1u)) {
            nearest.record = record + 1u;
            least_rank = rank;
          }
          continue;
        }
        [branch]
        if (same) {
          if (SameBits(past_rows, rows)) Offer(record, past_place, PastBones(record), 0.f, tie, ahead_fit);
          continue;
        }
        const float3 come = place - past_place;
        const float from_ahead = length(come - way);
        // One that was only seen, standing: he may start from there, no more is known of him.
        if (from_ahead >= own && !SoldierPlaced(state)) continue;
        const uint bones = PastBones(record);
        const float done = (squared > 0.f) ? saturate(dot(come, way) / squared) : 0.f;
        Offer(record, past_place, bones, from_ahead, tie, ahead_fit);
        Offer(record, past_place, bones, length(come - way * done), tie, way_fit);
        if (step == PAST_STOOD) Offer(record, past_place, bones, min(from_ahead, length(come)), tie, near_fit);
      }
      if (next != 0u) motion_walk_cut = true;
    }
    if (walk != 0u) break;
    const bool ahead_doubt = OtherWay(ahead_fit, way_fit, tie) < max(clear * ahead_fit.from, own) || !SeenWhole(ahead_fit, scale);
    if (Clear(ahead_fit, own, clear, tie) && !(ahead_doubt && step == PAST_STOOD)) {
      nearest = ahead_fit;
      from = nearest.from;
      flags = SOLDIER_STEADY | (ahead_doubt ? SOLDIER_DOUBT : 0u);
    } else if (step == PAST_AHEAD || same) {
      break;
    } else if (Clear(way_fit, own, clear, tie) && SeenWhole(way_fit, scale)) {
      nearest = way_fit;
      from = own + nearest.from;
      flags = SOLDIER_DOUBT;
    } else if (step == PAST_STOOD && Clear(near_fit, reach / SOLDIER_CLEAR_NEAR, SOLDIER_CLEAR_NEAR, tie)
               && OtherWay(near_fit, way_fit, tie) >= max(SOLDIER_CLEAR_NEAR * near_fit.from, own) && SeenWhole(near_fit, scale)) {
      // Further off than this the next one could stand outside the reach, unseen.
      nearest = near_fit;
      from = 2.f * own + nearest.from;
      flags = SOLDIER_DOUBT;
    }
    if (!nearest.other_pose) break;
    nearest.record = 0u;
    ReadPose(rows, block, soldier_records[id * 4u + 3u].x, pose);
  }
  return (nearest.record != 0u) ? (nearest.record | (same ? 0u : flags)) : 0u;
}

// An instance's answer, and its record's state for the next frame: the velocity, kept where the time stood and, until the
// whole frame is known (SoldierHalted), where the soldier did; and his number, only where the table names him: one found
// by place may be another, and by number none may be wrong. Without a past: the guesses Guess left (`guessed`), or none.
void Answer(uint id, uint2 past, uint4 rows[3], uint who, bool guessed)
{
  float3 velocity = 0.f;
  uint flags = 0u;
  bool moved = false;
  uint4 guesses[2] = {(uint4)0u, (uint4)0u};
  if (past.x != 0u) {
    [branch]
    if ((past.x & SOLDIER_MOVED) != 0u) {
      const float3 move = soldier_moves[past.x & ~SOLDIER_MOVED].xyz;
      moved = any(move != 0.f);
      if (soldier_time_step > 0.f) {
        velocity = -move / soldier_time_step;
        flags = SOLDIER_PLACED;
      }
    } else {
      const uint state_at = (past.x - 1u) * SOLDIER_STATE_TEXELS;
      const uint4 state = soldier_past_states[state_at];
      uint4 past_rows[3];
      ReadPastRows(past.x - 1u, past_rows);
      moved = !SameBits(past_rows, rows);
      velocity = SoldierVelocity(state);
      flags = SoldierPlaced(state) ? SOLDIER_PLACED : 0u;
      if (soldier_time_step > 0.f) {
        if (moved) {
          velocity = (SoldierPlace(rows) - SoldierPlace(past_rows)) / soldier_time_step;
          flags = SOLDIER_PLACED;
        } else {
          flags |= SOLDIER_STOOD;
        }
      }
      if ((flags & SOLDIER_PLACED) == 0u) {
        guesses[0] = soldier_past_states[state_at + 1u];
        guesses[1] = soldier_past_states[state_at + 2u];
      }
    }
  }
  soldier_pasts[id * 2u] = past.x;
  soldier_pasts[id * 2u + 1u] = past.y;
  soldier_states[id * SOLDIER_STATE_TEXELS] = uint4(asuint(velocity), who | flags);
  if (!guessed) {
    soldier_states[id * SOLDIER_STATE_TEXELS + 1u] = guesses[0];
    soldier_states[id * SOLDIER_STATE_TEXELS + 2u] = guesses[1];
  }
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
    Answer(id, 0u, rows, who, false);
    return;
  }
  if (other == SOLDIER_NOBODY) {
    Count(COUNT_SPRITE);
    Answer(id, uint2(SOLDIER_MOVED | index, 0u), rows, who, false);
    return;
  }
  const uint record = (same != SOLDIER_NOBODY) ? same : other;
  uint ignored;
  InterlockedMin(soldier_taken_by[record], id, ignored);
  if (same != SOLDIER_NOBODY || one_row) {
    Count((same != SOLDIER_NOBODY) ? COUNT_NUMBER : COUNT_NUMBER_BONES);
    Answer(id, record + 1u, rows, who, false);
  } else {
    Count(COUNT_PENDING);
    soldier_asks[id * 2u] = who;
    Answer(id, uint2(record + 1u, SOLDIER_OPEN), rows, who, false);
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

// The answer of another part drawn with the same rows and bone row, of the first such instance that has one; x 0: none has.
// `waits`: one before this one has none either, so that one asks for both (PAST_ANY). An answer being written meanwhile is
// the same one.
uint2 SiblingPast(uint id, uint4 rows[3], uint bones, out bool waits)
{
  uint first = SOLDIER_NOBODY;
  uint2 answer = 0u;
  waits = false;
  uint next = soldier_sibling_cells[SiblingCell(rows, bones)];
  [loop]
  for (uint steps = 0u; next != 0u && steps < MOTION_LIST_STEPS; ++steps) {
    const uint sibling = next - 1u;
    next = soldier_sibling_next[sibling];
    uint4 sibling_rows[3];
    ReadRows(sibling, sibling_rows);
    if (!SameBits(sibling_rows, rows)
        || SoldierBones(soldier_blocks[sibling / SOLDIER_BLOCK], soldier_records[sibling * 4u + 3u].x) != bones) continue;
    const uint2 past = uint2(soldier_pasts[sibling * 2u], soldier_pasts[sibling * 2u + 1u]);
    if (past.x == SOLDIER_OPEN || past.y == SOLDIER_OPEN) {
      waits = waits || sibling < id;
    } else if (past.x != 0u && sibling < first) {
      first = sibling;
      answer = past;
    }
  }
  if (next != 0u) motion_walk_cut = true;
  return answer;
}

// Settles the last step's ask: the record is the instance's that took it, and its twin's (the same mesh drawn again with
// the same rows, Remix :237-258).
bool Settled(uint id, uint4 rows[3], uint4 block, uint count)
{
  const uint ask = soldier_asks[id * 2u];
  const uint asked = ask & SOLDIER_ASKED;
  if (asked == 0u || ((ask & SOLDIER_STEADY) == 0u && (soldier_least[asked - 1u] & SOLDIER_CONTESTED) != 0u)) return false;
  const uint taker = soldier_taken_by[asked - 1u];
  bool wins = taker == id;
  [branch]
  if (!wins && taker != SOLDIER_NOBODY && all(soldier_blocks[taker / SOLDIER_BLOCK].xy == block.xy)) {
    uint4 taker_rows[3];
    ReadRows(taker, taker_rows);
    wins = SameBits(taker_rows, rows);
  }
  if (wins) {
    Count(count);
    Answer(id, asked, rows, 0u, false);
  }
  return wins;
}

// `distance_from`: within a step who is where the record's velocity puts it comes before who is on its way (NearestRecord),
// and a later step's asks before an earlier one's: a record whose nearest asker was not trusted is asked for again.
void AskFor(uint id, uint ask, float distance_from)
{
  const float from = distance_from + ((soldier_phase == PAST_AHEAD) ? 6.f : ((soldier_phase == PAST_STOOD) ? 4.f : ((soldier_phase == PAST_GUESS) ? 2.f : 0.f)));
  soldier_asks[id * 2u] = ask;
  soldier_asks[id * 2u + 1u] = asuint(from);
  if ((ask & SOLDIER_ASKED) != 0u) {
    uint ignored;
    InterlockedMin(soldier_least[(ask & SOLDIER_ASKED) - 1u], asuint(from), ignored);
  }
}

void Ask(uint step, uint id, uint4 rows[3], uint4 block)
{
  float from;
  const uint ask = NearestRecord(step, id, rows, block, from);
  AskFor(id, ask, from);
}

// For one still without an answer: the record whose guess leads here, if no other's does (a record only seen the frame
// before); and his own guesses, the velocities from the nearest records nobody took, those that led here first: in a dense
// formation several lead, frame after frame, until those with one answer have taken theirs (motion_past.cs PHASE_FIT takes
// the one that came the least way: right for objects apart, wrong for a third of such a formation). Where most of his block
// have no guess that leads to them, the men came further than their guesses reach, and one that does lead somewhere is chance.
void Guess(uint id, uint4 rows[3], uint4 block, bool kind_seen)
{
  const float scale = PlacementScale(soldier_campaign);
  const float cell_size = MOTION_WIDE * scale;
  const float wide = (soldier_campaign != 0u) ? cell_size : min(cell_size, SOLDIER_FASTEST * soldier_time_step);
  const float3 place = SoldierPlace(rows);
  float4 guesses[MOTION_GUESSES];
  float nearest[MOTION_GUESSES];
  uint guess;
  for (guess = 0u; guess < MOTION_GUESSES; ++guess) {
    guesses[guess] = 0.f;
    nearest[guess] = wide;
  }
  SoldierFit lead = NoFit();
  if (kind_seen && soldier_time_step > 0.f && MotionPlaceUsable(place, cell_size)) {
    const uint kind = SoldierKind(block);
    const int3 low = int3(floor(place / cell_size)) - 1;
    [loop]
    for (uint around = 0u; around < 27u; ++around) {
      const int3 cell = low + int3(around % 3u, (around / 3u) % 3u, around / 9u);
      uint next = soldier_cells[MotionCell(cell, kind, soldier_last_cell)];
      [loop]
      for (uint steps = 0u; next != 0u && steps < MOTION_LIST_STEPS; ++steps) {
        const uint record = (next - 1u) / SOLDIER_ENTRIES;
        const uint4 at = soldier_entries[next - 1u];
        next = at.w & SOLDIER_NEXT;
        const float3 past_place = asfloat(at.xyz);
        const float3 come = place - past_place;
        const float move = length(come);
        // Another cell's in the same list: looked at from its own, once.
        if (move >= wide || any(int3(floor(past_place / cell_size)) != cell) || any(soldier_past_blocks[record / SOLDIER_BLOCK].xy != block.xy)) continue;
        const uint state_at = record * SOLDIER_STATE_TEXELS;
        float fit = MOTION_FAR;
        [branch]
        if ((soldier_past_states[state_at].w & SOLDIER_PLACED) == 0u) {
          for (guess = 0u; guess < MOTION_GUESSES; ++guess) {
            const uint4 words = soldier_past_states[state_at + 1u + guess / 2u];
            const float4 past_guess = SoldierUnpackGuess(((guess & 1u) == 0u) ? words.xy : words.zw);
            if (past_guess.w != 0.f) {
              fit = min(fit, distance(past_guess.xyz * soldier_time_step, come));
            }
          }
        }
        const bool leads = fit < MOTION_OWN * scale;
        if (leads) Offer(record, past_place, PastBones(record), fit, MOTION_TIE * scale, lead);
        float4 candidate = float4(come / soldier_time_step, 1.f);
        float candidate_rank = leads ? (fit - wide) : move;
        // A mesh drawn twice has two records at one place: one guess.
        for (guess = 0u; guess < MOTION_GUESSES; ++guess) {
          if (guesses[guess].w != 0.f && distance(guesses[guess].xyz * soldier_time_step, come) < MOTION_TIE * scale) {
            candidate_rank = MOTION_FAR;
          }
        }
        for (guess = 0u; guess < MOTION_GUESSES; ++guess) {
          if (candidate_rank < nearest[guess]) {
            const float4 further = guesses[guess];
            const float further_rank = nearest[guess];
            guesses[guess] = candidate;
            nearest[guess] = candidate_rank;
            candidate = further;
            candidate_rank = further_rank;
          }
        }
      }
      if (next != 0u) motion_walk_cut = true;
    }
  }
  soldier_states[id * SOLDIER_STATE_TEXELS + 1u] = uint4(SoldierPackGuess(guesses[0]), SoldierPackGuess(guesses[1]));
  soldier_states[id * SOLDIER_STATE_TEXELS + 2u] = uint4(SoldierPackGuess(guesses[2]), SoldierPackGuess(guesses[3]));
  const uint led = (lead.record != 0u) ? SOLDIER_STEADY : 0u;
  AskFor(id, led | ((led != 0u && lead.next == MOTION_FAR) ? (lead.record | SOLDIER_DOUBT) : 0u), lead.from);
}

void Find(uint id, uint4 block)
{
  uint ignored;
  [branch]
  if (soldier_phase == PAST_CLAIM) {
    const uint ask = soldier_asks[id * 2u];
    const uint asked = ask & SOLDIER_ASKED;
    // Two thirds of the block's others [OURS, between a unit that goes on (85 % and more) and one that brakes (under 30 %)].
    const uint others = (((ask & SOLDIER_STEADY) != 0u) ? group_steady : group_asked) - 1u;
    const bool trusted = (ask & SOLDIER_DOUBT) == 0u || 3u * others >= 2u * (group_moving - 1u);
    if (soldier_pasts[id * 2u] == SOLDIER_OPEN && asked != 0u) {
      if ((soldier_least[asked - 1u] & ~SOLDIER_CONTESTED) != soldier_asks[id * 2u + 1u]) {
        InterlockedOr(soldier_least[asked - 1u], SOLDIER_CONTESTED, ignored);
      } else if (trusted) {
        InterlockedMin(soldier_taken_by[asked - 1u], id, ignored);
      }
    }
    return;
  }

  uint4 rows[3];
  [branch]
  if (soldier_phase == PAST_NAME) {
    ReadRows(id, rows);
    soldier_asks[id * 2u] = 0u;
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
      Answer(id, 0u, rows, who, false);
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
    if (past.x != 0u && !bones_open) {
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
    bool waits;
    const uint2 sibling = SiblingPast(id, rows, bones, waits);
    if (bones_open) soldier_asks[id * 2u] = 0u;
    if (sibling.x != 0u) {
      Count(open ? COUNT_SIBLING : COUNT_NUMBER_POSE);
      Answer(id, uint2(open ? sibling.x : past.x, sibling.y), rows, who, false);
    } else if (bones_open) {
      Count(COUNT_NUMBER_POSE);
      Answer(id, uint2(past.x, NearestBones(id, rows, block, who)), rows, who, false);
    } else if (soldier_phase == PAST_ANY && waits) {
      AskFor(id, 0u, MOTION_FAR);
    } else if (soldier_phase == PAST_ANY) {
      Ask(PAST_ANY, id, rows, block);
    } else {
      Count(COUNT_NONE);
      Answer(id, 0u, rows, 0u, true);
    }
    return;
  }

  if (!open) return;
  const bool kind_seen = soldier_number_cells[SoldierKindCell(block)] != 0u;
  if (soldier_phase < PAST_PLACED && !kind_seen) return;
  if (soldier_phase == PAST_SAME) {
    float from;
    const uint record = NearestRecord(PAST_SAME, id, rows, block, from);
    if (record != 0u) {
      InterlockedMin(soldier_taken_by[record - 1u], id, ignored);
      Count(COUNT_SAME);
      Answer(id, record, rows, 0u, false);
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
  } else if (soldier_phase == PAST_GUESS) {
    Guess(id, rows, block, kind_seen);
  } else if (soldier_phase == PAST_GUESSED) {
    Settled(id, rows, block, COUNT_GUESSED);
  } else {
    Settled(id, rows, block, COUNT_ANY);
  }
}

[numthreads(64, 1, 1)]
void main(uint in_block : SV_GroupIndex, uint3 group : SV_GroupID)
{
  if (in_block < SOLDIER_COUNTS) group_counts[in_block] = 0u;
  if (in_block == 0u) {
    group_steady = 0u;
    group_asked = 0u;
    group_moving = 0u;
  }
  GroupMemoryBarrierWithGroupSync();
  const uint block_index = soldier_first_block + group.x;
  const uint4 block = soldier_blocks[block_index];
  const uint id = block_index * SOLDIER_BLOCK + in_block;
  const bool used = in_block < SoldierBlockRecords(block);
  if (soldier_phase == PAST_CLAIM) {
    const uint ask = soldier_asks[id * 2u];
    const bool open = soldier_pasts[id * 2u] == SOLDIER_OPEN;
    // Answered ones keep their last ask; one that waits for a bone row has a number there.
    if (used && (open || (ask != 0u && soldier_pasts[id * 2u + 1u] != SOLDIER_OPEN))) {
      InterlockedAdd(group_moving, 1u);
      if ((ask & SOLDIER_STEADY) != 0u) InterlockedAdd(group_steady, 1u);
      if ((ask & SOLDIER_ASKED) != 0u) InterlockedAdd(group_asked, 1u);
    }
    GroupMemoryBarrierWithGroupSync();
  }
  if (used) {
    Find(id, block);
    if (motion_walk_cut) Count(COUNT_CUT);
  }
  GroupMemoryBarrierWithGroupSync();
  if (in_block < SOLDIER_COUNTS && group_counts[in_block] != 0u) {
    uint ignored;
    InterlockedAdd(soldier_counts[in_block], group_counts[in_block], ignored);
  }
}
