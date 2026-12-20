/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Object motion's pasts by place (object_motion.hpp with Shaders::past_compute_shader; motion_past.hlsli holds the rule):
// LISTS before a frame's first rigid draw (last frame's records listed by their places at this frame's time), the others
// in turn after its last one. The frame's objects are its draws' instances, streamed out by motion_record_*.vs.
#include "./motion_past.hlsli"

Buffer<uint4> motion_objects : register(t0);  // four per object: rows 0-2, (mesh key, its draw's slot, 0, 0)

// A record's claim: the least (MotionCost << 17 | object) that asked for it, MOTION_FREE: nobody.
RWBuffer<uint> motion_claims : register(u0);
// Two per object: the record + 1 it asks for (PICK_...), and its claim.
RWBuffer<uint> motion_picks : register(u1);
RWBuffer<uint4> motion_kept : register(u2);
// Per draw slot 1 when an object of it moved, 2 when one stood still, 4 when one has no past (which meshes move: the CPU
// reads them back); then the counts (COUNT_...).
RWBuffer<uint> motion_slot_flags : register(u3);
// The lists made: last frame's records by place, or those nobody took.
RWBuffer<uint> motion_list_cells : register(u4);
RWBuffer<uint> motion_list_next : register(u5);

cbuffer motion_past_frame : register(b0)
{
  uint motion_count;        // this pass's objects (LISTS, FREE: last frame's records)
  uint motion_phase;
  uint motion_has_past;     // last frame's records are there
  uint motion_campaign;     // PlacementScale
  uint motion_last_cell;    // the lists' cells - 1
  float motion_time_step;   // this frame's time_in_sec - last frame's
  uint motion_count_at;     // the counts' place in motion_slot_flags
  uint motion_unused;
}

static const uint PHASE_LISTS = 0u;
static const uint PHASE_CLAIM = 1u;
static const uint PHASE_SETTLE = 2u;
static const uint PHASE_FREE = 3u;
static const uint PHASE_FIT = 4u;
static const uint PHASE_WIN = 5u;

static const uint MOTION_FREE = 0xFFFFFFFFu;
static const uint PICK_NONE = 0u;
static const uint PICK_DONE = 0xFFFFFFFFu;  // its past is settled
static const uint PICK_LOST = 0xFFFFFFFEu;  // another object got its record: a new one, without a fit
static const uint COUNT_LOST = 0u;
static const uint COUNT_CUT = 1u;  // walks that ended at MOTION_LIST_STEPS

void ListRecord(uint entry, uint cell)
{
  uint first;
  InterlockedExchange(motion_list_cells[cell], entry + 1u, first);
  motion_list_next[entry] = first;
}

void KeepRecord(uint object, float4 rows[3], uint mesh, uint slot, uint trusted, float3 velocity)
{
  const uint first = object * MOTION_RECORD_TEXELS;
  motion_kept[first] = asuint(rows[0]);
  motion_kept[first + 1u] = asuint(rows[1]);
  motion_kept[first + 2u] = asuint(rows[2]);
  motion_kept[first + 3u] = uint4(mesh, trusted, slot, 0u);
  motion_kept[first + 4u] = uint4(asuint(velocity), 0u);
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  if (id.x >= motion_count) return;
  const float scale = PlacementScale(motion_campaign);
  const float wide = MOTION_WIDE * scale;

  [branch]
  if (motion_phase == PHASE_LISTS || motion_phase == PHASE_FREE) {
    float4 rows[3];
    uint4 state;
    float3 velocity;
    MotionReadRecord(id.x, rows, state, velocity);
    const float3 place = MotionPlace(rows);
    if (motion_phase == PHASE_FREE) {
      // Cells of the wide reach: an object looks at its own and the 26 round it.
      if (motion_claims[id.x] == MOTION_FREE && MotionPlaceUsable(place, wide)) {
        ListRecord(id.x, MotionCell(int3(floor(place / wide)), state.x, motion_last_cell));
      }
      return;
    }
    const float size = MOTION_CELL * scale;
    if (!MotionPlaceUsable(place, size)) return;
    const int3 home = int3(floor(place / size));
    ListRecord(2u * id.x, MotionCell(home, state.x, motion_last_cell));
    const float3 ahead = place + velocity * motion_time_step;
    if (state.y == MOTION_TRUSTED && MotionPlaceUsable(ahead, size)) {
      const int3 next_home = int3(floor(ahead / size));
      if (any(next_home != home)) ListRecord(2u * id.x + 1u, MotionCell(next_home, state.x, motion_last_cell));
    }
    return;
  }

  const uint4 object = motion_objects[id.x * 4u + 3u];
  const uint mesh = object.x;
  const uint slot = object.y;
  float4 rows[3] = {asfloat(motion_objects[id.x * 4u]), asfloat(motion_objects[id.x * 4u + 1u]), asfloat(motion_objects[id.x * 4u + 2u])};
  const float3 place = MotionPlace(rows);
  uint ignored;

  [branch]
  if (motion_phase == PHASE_CLAIM) {
    // 1: the past its draw had; a record asked for twice goes to the least cost, then to the first object.
    uint pick = PICK_NONE;
    uint claim = MOTION_FREE;
    if (motion_has_past != 0u) {
      const MotionPast past = MotionOwnPast(rows, mesh, motion_last_cell, motion_time_step, scale);
      if (past.record != 0u) {
        pick = past.record;
        claim = (MotionCost(past.from, MotionTurn(past.rows, rows), scale) << 17) | id.x;
        InterlockedMin(motion_claims[past.record - 1u], claim);
      }
      if (motion_walk_cut) InterlockedAdd(motion_slot_flags[motion_count_at + COUNT_CUT], 1u, ignored);
    }
    motion_picks[id.x * 2u] = pick;
    motion_picks[id.x * 2u + 1u] = claim;
    return;
  }

  const uint pick = motion_picks[id.x * 2u];
  const uint claim = motion_picks[id.x * 2u + 1u];
  const bool wins = pick != PICK_NONE && pick < PICK_LOST && motion_claims[pick - 1u] == claim;

  [branch]
  if (motion_phase == PHASE_SETTLE) {
    // 2: the object that holds its record's claim goes on from it, standing (equal rows: no velocity) or moving.
    if (!wins) {
      InterlockedOr(motion_slot_flags[slot], 4u, ignored);
      if (pick != PICK_NONE) {
        motion_picks[id.x * 2u] = PICK_LOST;
        InterlockedAdd(motion_slot_flags[motion_count_at + COUNT_LOST], 1u, ignored);
      }
      return;
    }
    float4 past_rows[3];
    uint4 state;
    float3 velocity;
    MotionReadRecord(pick - 1u, past_rows, state, velocity);
    const bool stands = MotionSameRows(past_rows, rows);
    InterlockedOr(motion_slot_flags[slot], stands ? 2u : 1u, ignored);
    uint trusted = state.y;
    if (motion_time_step > 0.f) {
      trusted = MOTION_TRUSTED;
      velocity = stands ? 0.f : (place - MotionPlace(past_rows)) / motion_time_step;
    }
    KeepRecord(id.x, rows, mesh, slot, trusted, velocity);
    for (uint guess = 0u; guess < MOTION_GUESSES; ++guess) {
      // The time stands: a record without a past keeps its guesses.
      motion_kept[id.x * MOTION_RECORD_TEXELS + 5u + guess] =
          (trusted == MOTION_TRUSTED) ? 0u : motion_past_records[(pick - 1u) * MOTION_RECORD_TEXELS + 5u + guess];
    }
    motion_picks[id.x * 2u] = PICK_DONE;
    return;
  }

  [branch]
  if (motion_phase == PHASE_FIT) {
    // 3: an object without a past looks at the records nobody took: one whose velocity, or one of whose guesses, leads here
    // is claimed; and its own guesses are the velocities from the four nearest. A guess never reaches a pixel or a flag.
    if (pick == PICK_DONE) return;
    float4 guesses[MOTION_GUESSES];
    float nearest[MOTION_GUESSES];
    uint guess;
    for (guess = 0u; guess < MOTION_GUESSES; ++guess) {
      guesses[guess] = 0.f;
      nearest[guess] = wide;
    }
    uint fit = PICK_NONE;
    uint least = MOTION_FREE;
    if (motion_has_past != 0u && motion_time_step > 0.f && MotionPlaceUsable(place, wide)) {
      const int3 low = int3(floor(place / wide)) - 1;
      [loop]
      for (uint around = 0u; around < 27u; ++around) {
        const int3 cell = low + int3(around % 3u, (around / 3u) % 3u, around / 9u);
        uint entry = motion_list_cells[MotionCell(cell, mesh, motion_last_cell)];
        [loop]
        for (uint steps = 0u; entry != 0u && steps < MOTION_LIST_STEPS; ++steps) {
          const uint record = entry - 1u;
          entry = motion_list_next[record];
          float4 past_rows[3];
          uint4 state;
          float3 velocity;
          MotionReadRecord(record, past_rows, state, velocity);
          const float3 past_place = MotionPlace(past_rows);
          // Another cell's in the same list: looked at from its own, once.
          if (state.x != mesh || any(int3(floor(past_place / wide)) != cell)) continue;
          const float move = distance(past_place, place);
          if (move >= wide) continue;
          float4 candidate = float4((place - past_place) / motion_time_step, 1.f);
          float candidate_move = move;
          for (guess = 0u; guess < MOTION_GUESSES; ++guess) {
            if (candidate_move < nearest[guess]) {
              const float4 further = guesses[guess];
              const float further_move = nearest[guess];
              guesses[guess] = candidate;
              nearest[guess] = candidate_move;
              candidate = further;
              candidate_move = further_move;
            }
          }
          if (pick == PICK_LOST) continue;
          bool leads = false;
          if (state.y == MOTION_TRUSTED) {
            leads = distance(past_place + velocity * motion_time_step, place) < MOTION_OWN * scale;
          } else {
            for (guess = 0u; guess < MOTION_GUESSES; ++guess) {
              const float4 past_guess = asfloat(motion_past_records[record * MOTION_RECORD_TEXELS + 5u + guess]);
              leads = leads || (past_guess.w != 0.f && distance(past_place + past_guess.xyz * motion_time_step, place) < MOTION_OWN * scale);
            }
          }
          const uint cost = MotionCost(move, MotionTurn(past_rows, rows), scale);
          if (leads && cost < least) {
            least = cost;
            fit = record + 1u;
          }
        }
        if (entry != 0u) motion_walk_cut = true;
      }
      if (motion_walk_cut) InterlockedAdd(motion_slot_flags[motion_count_at + COUNT_CUT], 1u, ignored);
    }
    KeepRecord(id.x, rows, mesh, slot, 0u, 0.f);
    for (guess = 0u; guess < MOTION_GUESSES; ++guess) {
      motion_kept[id.x * MOTION_RECORD_TEXELS + 5u + guess] = asuint(guesses[guess]);
    }
    motion_picks[id.x * 2u] = fit;
    if (fit != PICK_NONE) {
      const uint bid = (least << 17) | id.x;
      motion_picks[id.x * 2u + 1u] = bid;
      InterlockedMin(motion_claims[fit - 1u], bid);
    }
    return;
  }

  // 4 (PHASE_WIN): the object that holds that claim moves on with the velocity it came with (none: it turns on the spot).
  if (!wins) return;
  float4 past_rows[3];
  uint4 state;
  float3 velocity;
  MotionReadRecord(pick - 1u, past_rows, state, velocity);
  KeepRecord(id.x, rows, mesh, slot, MOTION_TRUSTED, (place - MotionPlace(past_rows)) / motion_time_step);
}
