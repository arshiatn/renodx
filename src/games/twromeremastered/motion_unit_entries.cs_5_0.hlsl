/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Last frame's soldiers for the next frame's draws (unit_motion.hpp, at the frame's end): every drawn soldier into a chain by his
// four numbers (motion_common.hlsli). TWINS 1 (motion_unit_twins): the second pass marks those that stand there twice in one mesh
// with different rows; it reads `mesh` and writes only the mark, so the order of the threads changes nothing.
#include "./motion_common.hlsli"

#ifndef TWINS
#define TWINS 0
#endif

cbuffer SoldierList : register(b0)
{
  uint g_draws;
  uint g_soldiers;
};

struct DrawnUnit {
  uint before;       // the soldiers of the draws in front of it
  uint mesh;
  uint table;        // 1: t8
  uint first_entry;  // where its tables start in ours: t8, the rows, the bones
  uint first_row;
  uint first_bone;
  uint known;        // 1: `rows` is the game's b0 row of the draw; 0: t_draw_constants has it
  uint unused;
  uint4 rows;
};
StructuredBuffer<uint4> t_draw_constants : register(t0);
StructuredBuffer<DrawnUnit> t_draws : register(t1);
StructuredBuffer<uint2> t_soldiers : register(t2);
StructuredBuffer<LookRecord> t_records : register(t3);
RWStructuredBuffer<SoldierEntry> t_rw_entries : register(u0);
RWBuffer<uint> t_rw_heads : register(u1);

[numthreads(64, 1, 1)]
void main(uint3 thread : SV_DispatchThreadID)
{
  const uint index = thread.x;
  if (index >= g_soldiers) return;
#if TWINS
  const SoldierEntry own = t_rw_entries[index];
  const uint4 numbers = SoldierNumbers(t_records, own.row);
  uint next = t_rw_heads[SoldierHead(numbers)];
  bool twin = false;
  [loop]
  for (uint step = 0u; step < SOLDIER_STEPS && next != 0u && !twin; ++step) {
    const SoldierEntry entry = t_rw_entries[next - 1u];
    next = entry.next & ~SOLDIER_TWIN;
    twin = entry.mesh == own.mesh && entry.row != own.row && all(SoldierNumbers(t_records, entry.row) == numbers);
  }
  if (twin) {
    uint before;
    InterlockedOr(t_rw_entries[index].next, SOLDIER_TWIN, before);
  }
#else
  uint draw = 0u;
  uint past = g_draws;
  [loop]
  while (past - draw > 1u) {
    const uint middle = (draw + past) >> 1u;
    if (t_draws[middle].before <= index) {
      draw = middle;
    } else {
      past = middle;
    }
  }
  const DrawnUnit unit = t_draws[draw];
  const uint4 constants = (unit.known != 0u) ? unit.rows : t_draw_constants[draw];
  const uint instance = index - unit.before;
  const uint2 soldier = (unit.table != 0u) ? t_soldiers[instance + constants.y + unit.first_entry]
                                           : uint2(instance + constants.y, instance * constants.w + constants.z);
  SoldierEntry entry;
  entry.row = soldier.x + unit.first_row;
  entry.bone = soldier.y + unit.first_bone;
  entry.mesh = unit.mesh;
  InterlockedExchange(t_rw_heads[SoldierHead(SoldierNumbers(t_records, entry.row))], index + 1u, entry.next);
  t_rw_entries[index] = entry;
#endif
}
