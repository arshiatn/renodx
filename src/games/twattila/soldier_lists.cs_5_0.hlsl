/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The lists soldier_past.cs looks a soldier's last frame up in (soldier_past.hlsli). They are made from last frame's
// records at the start of this frame's look-up, not at the end of last frame: a record's second place needs this frame's
// time step. One exchange an entry; the buffers hold every entry of last frame's exact count, so none is left out.
#include "./soldier_past.hlsli"

Buffer<uint> soldier_taken_by : register(t5);  // FREE: soldier_past.cs's claims
Buffer<uint> soldier_counts : register(t6);    // ARGUMENTS

RWBuffer<uint> soldier_cells : register(u0);
RWBuffer<uint4> soldier_entries : register(u1);
RWBuffer<uint> soldier_number_cells : register(u2);
RWBuffer<uint4> soldier_numbers : register(u3);  // one a record: (who, mesh key, SoldierBones, next + 1)
RWBuffer<uint> soldier_arguments : register(u4);

static const uint LISTS_NUMBER = 0u;     // the records that have a number, and every kind
static const uint LISTS_PLACE = 1u;      // every record, by its mesh
static const uint LISTS_FREE = 2u;       // the records nobody took, whatever their mesh, along their way
static const uint LISTS_ARGUMENTS = 3u;  // one thread: the later dispatches' sizes (0 when nobody needs them)
static const uint LISTS_WIDE = 4u;       // the records nobody took, by their mesh, where they stood, in cells of MOTION_WIDE

void ListPlace(uint entry, float3 place, float cell, uint kind, uint flags)
{
  const float size = cell * PlacementScale(soldier_campaign);
  if (!MotionPlaceUsable(place, size)) return;
  uint next;
  InterlockedExchange(soldier_cells[MotionCell(int3(floor(place / size)), kind, soldier_last_cell)], entry + 1u, next);
  soldier_entries[entry] = uint4(asuint(place), next | flags);
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID, uint in_block : SV_GroupIndex, uint3 group : SV_GroupID)
{
  [branch]
  if (soldier_phase == LISTS_ARGUMENTS) {
    if (id.x == 0u) {
      const bool unnamed = soldier_counts[COUNT_UNNAMED] != 0u;
      const bool pending = soldier_counts[COUNT_PENDING] != 0u;
      soldier_arguments[0] = unnamed ? soldier_block_count : 0u;
      soldier_arguments[3] = unnamed ? soldier_past_block_count : 0u;
      soldier_arguments[6] = pending ? soldier_block_count : 0u;
      soldier_arguments[9] = pending ? soldier_past_block_count : 0u;
      soldier_arguments[12] = pending ? (soldier_first_block + soldier_block_count) : 0u;
      for (uint set = 0u; set < 5u; ++set) {
        soldier_arguments[set * 3u + 1u] = 1u;
        soldier_arguments[set * 3u + 2u] = 1u;
      }
    }
    return;
  }

  const uint4 block = soldier_past_blocks[group.x];
  if (in_block >= SoldierBlockRecords(block)) return;
  const uint4 state = soldier_past_states[id.x * SOLDIER_STATE_TEXELS];

  [branch]
  if (soldier_phase == LISTS_NUMBER) {
    if (in_block == 0u) soldier_number_cells[SoldierKindCell(block)] = 1u;
    const uint who = state.w & SOLDIER_WHO;
    if (who != 0u) {
      uint next;
      InterlockedExchange(soldier_number_cells[(who & SOLDIER_INDEX_MASK) & (SOLDIER_NUMBER_CELLS - 1u)], id.x + 1u, next);
      soldier_numbers[id.x] = uint4(who, block.x, SoldierBones(block, soldier_past_records[id.x * 4u + 3u].x), next);
    }
    return;
  }

  const float3 place = asfloat(uint3(soldier_past_records[id.x * 4u].w, soldier_past_records[id.x * 4u + 1u].w,
                                     soldier_past_records[id.x * 4u + 2u].w));
  const float3 way = SoldierVelocity(state) * soldier_time_step;
  const float3 ahead = place + way;
  const float scale = PlacementScale(soldier_campaign);
  const bool seen = (state.w & (SOLDIER_PLACED | SOLDIER_STOOD)) == 0u;
  if (soldier_phase == LISTS_FREE) {
    if (soldier_taken_by[id.x] == SOLDIER_NOBODY && !seen) {
      const uint spans = SoldierSpans(length(way), SOLDIER_ANY_SPAN * scale, SOLDIER_ENTRIES);
      for (uint span = 0u; span < spans; ++span) {
        ListPlace(SOLDIER_ENTRIES * id.x + span, place + way * (((float)span + 0.5f) / (float)spans), SOLDIER_ANY_CELL, 0u, 0u);
      }
    }
  } else if (soldier_phase == LISTS_WIDE) {
    if (soldier_taken_by[id.x] == SOLDIER_NOBODY) {
      ListPlace(SOLDIER_ENTRIES * id.x, place, MOTION_WIDE, SoldierKind(block), 0u);
    }
  } else {
    ListPlace(SOLDIER_ENTRIES * id.x, place, SOLDIER_CELL, SoldierKind(block), seen ? SOLDIER_SEEN : 0u);
    if (any(asuint(ahead) != asuint(place))) {
      ListPlace(SOLDIER_ENTRIES * id.x + 1u, ahead, SOLDIER_CELL, SoldierKind(block), 0u);
      const uint spans = SoldierSpans(length(way), SOLDIER_SPAN * scale, SOLDIER_SPANS);
      for (uint between = 1u; between < spans; ++between) {
        ListPlace(SOLDIER_ENTRIES * id.x + 1u + between, place + way * ((float)between / (float)spans), SOLDIER_CELL, SoldierKind(block), 0u);
      }
    }
  }
}
