/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila rigid motion (object_motion.hpp), once a frame after its draws: the rigid objects' records of this frame (their
// instances' world rows, by motion_record_*.vs through stream output, with the mesh key and the draw's slot) matched
// against last frame's table (motion.hlsli: the same mesh nearest where it was predicted to be; one not found yet is
// looked for further out, unless something else of the mesh is nearer), then put in this frame's table where they will
// be next frame (position + velocity), in every cell within PLACEMENT_REACH of it. Each draw's slot gets 1 when an
// instance moved (MOTION_OWN_CLOCK: or its own clock ran: a standing effect is then recorded and drawn every frame), 2 when
// one stood still, 4 when one was not found (the CPU reads them back: which meshes move).
#include "./motion.hlsli"

Buffer<uint4> motion_records : register(t0);  // four per record: rows 0-2, (mesh key, draw slot, its own clock or 0, 0)
RWBuffer<uint> motion_keys : register(u0);
RWBuffer<uint4> motion_placements : register(u1);
RWBuffer<uint> motion_slot_flags : register(u2);

cbuffer motion_rigid : register(b0)
{
  uint4 motion_rigid;  // x the records, y 1: last frame's table written, z 1: the campaign map (PlacementScale)
}

// Further out for a record not found by its prediction: a new fast object (its first frame had no velocity yet).
static const float BOOTSTRAP_REACH = max(2.5f, PLACEMENT_REACH);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  if (id.x >= motion_rigid.x) return;
  const uint4 extra = motion_records[id.x * 4u + 3u];
  const uint mesh = extra.x;
  const uint slot = extra.y;
  float4 rows[3] = {asfloat(motion_records[id.x * 4u]), asfloat(motion_records[id.x * 4u + 1u]), asfloat(motion_records[id.x * 4u + 2u])};
  const float3 position = float3(rows[0].w, rows[1].w, rows[2].w);
#ifdef MOTION_OWN_CLOCK
  const float clock = asfloat(extra.z);
#else
  const float clock = 0.f;
#endif

  // Last frame's: by prediction within PLACEMENT_REACH, else (no velocity yet) further out.
  bool found = false;
  float3 previous_position = position;
  float4 previous_rows[3] = rows;
  float previous_clock = clock;
  float nearest_pose = 0.f;
  const float scale = PlacementScale(motion_rigid.z);
  if (motion_rigid.y != 0u) {
    float nearest = PLACEMENT_REACH * PLACEMENT_REACH * scale * scale;
    const int2 center = int2(floor(position.xz / (PLACEMENT_CELL * scale)));
    const int reach = (int)ceil(BOOTSTRAP_REACH / PLACEMENT_CELL);
    for (int search = 0; search < 2 && !found; ++search) {
      const int spread = (search == 0) ? 0 : reach;
      if (search == 1) nearest = BOOTSTRAP_REACH * BOOTSTRAP_REACH * scale * scale;
      [loop]
      for (int z = -spread; z <= spread; ++z) {
        [loop]
        for (int x = -spread; x <= spread; ++x) {
          const uint first = PlacementCell(center + int2(x, z), mesh) * PLACEMENT_SLOTS;
          [loop]
          for (uint candidate = first; candidate < first + PLACEMENT_SLOTS; ++candidate) {
            if (motion_previous_keys[candidate] == 0u) break;
            const uint4 candidate_extra = motion_previous_placements[candidate * 4u + 3u];
            if (candidate_extra.x != mesh) continue;
            const float4 row0 = asfloat(motion_previous_placements[candidate * 4u]);
            const float4 row1 = asfloat(motion_previous_placements[candidate * 4u + 1u]);
            const float4 row2 = asfloat(motion_previous_placements[candidate * 4u + 2u]);
            const float3 velocity = MotionRigidVelocity(candidate_extra);
            // The second search only for objects without a velocity yet.
            if (search == 1 && any(velocity != 0.f)) continue;
            const float3 offset = float3(row0.w, row1.w, row2.w) + velocity - position;
            const float distance_squared = dot(offset, offset);
            const float pose_apart = abs(MotionRigidClock(candidate_extra) - clock) + MotionTurnApart(rows, row0, row1, row2);
            if (distance_squared < nearest || (distance_squared == nearest && pose_apart < nearest_pose)) {
              nearest = distance_squared;
              nearest_pose = pose_apart;
              previous_clock = MotionRigidClock(candidate_extra);
              previous_rows[0] = row0;
              previous_rows[1] = row1;
              previous_rows[2] = row2;
              previous_position = float3(row0.w, row1.w, row2.w);
              found = true;
            }
          }
        }
      }
    }
  }
  const bool moved = found && (any(abs(rows[0] - previous_rows[0]) > 1e-4f) || any(abs(rows[1] - previous_rows[1]) > 1e-4f)
                               || any(abs(rows[2] - previous_rows[2]) > 1e-4f) || clock != previous_clock);
  uint ignored;
  InterlockedOr(motion_slot_flags[slot], found ? (moved ? 1u : 2u) : 4u, ignored);

  // This frame's record, where it will be next frame.
  const float3 velocity = found ? position - previous_position : 0.f;
  const float3 predicted = position + velocity;
  uint key = (mesh * 2654435761u) ^ (asuint(rows[0].w) * 2246822519u) ^ (asuint(rows[1].w) * 3266489917u)
             ^ (asuint(rows[2].w) * 668265263u);
#ifdef MOTION_OWN_CLOCK
  key ^= asuint(clock) * 374761393u;  // two effects at one place: a record each
  const uint4 placed = uint4(mesh, f32tof16(velocity.x) | (f32tof16(velocity.y) << 16), f32tof16(velocity.z), asuint(clock));
#else
  const uint4 placed = uint4(mesh, asuint(velocity));
#endif
#ifdef MOTION_OWN_TURN
  // Several at one place, each turned its own way: a record each. Each number's sign is brought down first: a product alone keeps it in the
  // top bit, where those of a turn and of its mirror (a and -a) cancel.
  [unroll]
  for (uint axis = 0; axis < 3; ++axis) {
    const uint3 turn = asuint(rows[axis].xyz);
    const uint3 mixed = (turn ^ (turn >> 16)) * uint3(2166136261u, 16777619u, 3432918353u);
    key = (key ^ mixed.x ^ mixed.y ^ mixed.z) * 461845907u;
  }
#endif
  MotionRecord(motion_keys, motion_placements, key | 1u, predicted.xz, rows, placed, scale);
}
