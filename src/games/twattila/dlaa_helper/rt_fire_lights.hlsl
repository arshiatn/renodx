/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Fires as lights: every triangle of a burning placement becomes a triangle light in NVIDIA's light list (NEE-AT, RTXPT
// 303b408), behind the torches, and the clusters behind the triangles. Its shape is RTXPT's (LightsBaker.cpp:578-830, below
// LBC; LightsBaker.hlsl:670-878, below LBS): room for whole meshes only, runs in mesh order, black triangles kept, clusters of
// 32, votes that carry over, the run's first light patched into the instance.
// [OURS: on the GPU, since the burn is a number in the game's instance stream; RTXPT walks its scene on the processor.]
// [OURS: the radiance. Attila's materials have no emission value. The one measure of a fire's brightness is the point light the
// game draws for it, its twin: a torch whose centre lies in the placement's box, in the mesh's own space, and that did not stand
// there before the fire (FIRE_MATCH). The triangles share
// the twin's flux F = 4 pi^2 k colour reach^2 by area x FireWeight, with k = 1/30 (the smooth fall-off) or 1/12 (the linear
// one). A large fire in full burn gives all of F (the sum of pi x radiance x area over the twin's triangles), any other a share
// of it, and at path hits the twin itself gives the rest (rt_fire_weight.hlsli FireReach, FireAlight): F in all, always.]
// The order is fixed and every float sum runs in it, so the same frame gives the same bytes.
//
// One pass per FIRE_MODE, a UAV barrier between them; fire_args is read as indirect arguments after FIRE_FIT.
//   0 FIRE_CLEAR  slots / 64      all bits, counts and patches
//   1 FIRE_LIST   slots / 64      the burning slots, in any order: only bits come from it
//   2 FIRE_MATCH  torches / 64    which torches a burning slot holds, and which slots hold one; reads the torches' part of
//                                 fire_current_to_past
//   3 FIRE_FIT    1               the runs of triangles, clusters and tasks; a slot that does not fit is left out whole
//   4 FIRE_AREA   indirect 0      a task's mean glows, as few of them anew as the scroll allows, and its area x weight
//   5 FIRE_SUM    indirect 1      a run's
//   6 FIRE_TWIN   torches / 64    a torch's over all its runs, W, and its fires' share: a twin where that is not 0
//   7 FIRE_SCALE  indirect 1      a run's radiance per weight, from its twins
//   8 FIRE_WRITE  indirect 0      the triangles, the clusters, the two history maps
//   9 FIRE_FILL   blocks / 64     the unused places: black, no history
//  10 FIRE_PATCH  indirect 1      the slot's entry: its first light, the scale, the form, the burn; the run kept for the next frame
// A frame without torches: FIRE_CLEAR alone, with no torches. Else the slots keep last frame's patches, whose lights are gone.
// A frame without a fire: all passes, FIRE_MATCH counts how long the torches stand there.
// FIRE_PACK_RTXDI: for the unified's list, which has no clusters (fire_cluster_block 0).
// Build: dxc -T cs_6_5 -enable-16bit-types -I <RTXPT>\Rtxpt\Shaders -D TARGET_D3D12 -D FIRE_MODE=<n>.
#include "./rt_fire_pack.hlsli"
#include "./rt_fire_inputs.hlsli"

#define FIRE_CLEAR 0
#define FIRE_LIST 1
#define FIRE_MATCH 2
#define FIRE_FIT 3
#define FIRE_AREA 4
#define FIRE_SUM 5
#define FIRE_TWIN 6
#define FIRE_SCALE 7
#define FIRE_WRITE 8
#define FIRE_FILL 9
#define FIRE_PATCH 10

static const uint TASK_TRIANGLES = 256u;       // [NV: LBS:31 LLB_MAX_TRIANGLES_PER_TASK]
static const uint CLUSTER_TRIANGLES = 32u;     // [NV: LBS:33 LLB_MAX_CLUSTER_SIZE]
static const uint UNCLUSTERED_TRIANGLES = 4u;  // no cluster up to so many [NV: LBS:34 LLB_CLUSTER_SKIP_TRIANGLE_COUNT]
static const uint MAX_TASKS = 65535u;          // [NV: LBS:37 LLB_MAX_PROC_TASKS]
static const uint WANTED_CAP = 1u << 24u;      // the wanted counts stop here, far past NVIDIA's most lights (2^21)
static const uint NO_LIGHT = NEEAT_INVALID_LIGHT_INDEX;
// A triangle's mean glow is two halves, each the mean of at most FIRE_READS points; a turn takes one of them anew. test/tw_rt_fire
// measures what the points leave to chance.
static const uint FIRE_READS = 128u;
static const float FIRE_TURN_SECONDS = 4.f / 60.f;  // at most so long from one turn to the next
// So many frames outside every fire, and a torch stood there before it. The burn may be some frames older than its light.
static const uint FIRE_TORCH_STOOD = 30u;
static const uint FIRE_TORCH_ROOM = 32768u;  // rt_light_list.hpp MAX_LISTED_TORCHES

struct FireRun {
  uint slot;
  uint triangles;
  uint first;          // its first triangle's light
  uint cluster;        // its first cluster's; NO_LIGHT: none
  uint task;           // its first task
  float area;          // area x weight
  float3 scale;        // radiance per weight
};

// A kept placement's run, by its key, for the next frame.
struct FirePast {
  uint frame;
  uint triangles;
  uint first;
  uint cluster;
};

cbuffer Fire : register(b0, space3) {
  uint fire_slot_count;
  uint fire_torch_count;
  uint fire_frame;  // counts up by one a frame; never 0
  float fire_time;  // the game's seconds
  // The blocks of the light list: absolute places. The host's: twice what fire_counts wanted last, at least 4,096 triangles.
  uint fire_first;
  uint fire_block;
  uint fire_cluster_first;
  uint fire_cluster_block;
  uint fire_task_block;  // the room of fire_tasks, fire_task_areas and fire_runs; at most MAX_TASKS
  uint fire_past_valid;  // 0: the light list starts over
  uint fire_past_first;  // the last frame's fire_first
  float fire_past_time;  // and its fire_time
  // The placement whose burn fire_counts gives, by its key; FIRE_NO_KEY: the one that burns least above fire_watched_above.
  uint fire_watched;
  float fire_watched_above;
};

RWStructuredBuffer<uint> fire_slot_bits : register(u0, space3);   // holds a torch
RWStructuredBuffer<uint> fire_torch_bits : register(u1, space3);  // held by a slot
RWStructuredBuffer<uint> fire_twin_bits : register(u2, space3);   // is a twin: triangles give some or all of its light at path hits
// x: the part of its light that triangles give; path hits read it and take 1 - x of the torch. y: per m2 of area x weight, x pi,
// before its fire's FireAlight.
RWStructuredBuffer<float2> fire_torch_shares : register(u3, space3);
RWStructuredBuffer<FireRun> fire_runs : register(u4, space3);
RWStructuredBuffer<uint2> fire_tasks : register(u5, space3);  // run, first triangle
RWStructuredBuffer<float> fire_task_areas : register(u6, space3);
// The two halves of a triangle's mean FireWeight without its FireBurnFactor, by its place in the triangles' block. The next frame's
// fire_past_means: the host swaps the two, so a larger block needs no copy.
RWStructuredBuffer<float2> fire_means : register(u7, space3);
RWStructuredBuffer<float2> fire_past_means : register(u17, space3);
RWStructuredBuffer<FirePast> fire_past : register(u8, space3);
// The frames a torch has stood outside every fire, FIRE_TORCH_STOOD at most, below the frame << 8. Two frames' lists of
// FIRE_TORCH_ROOM, the even frames' first.
RWStructuredBuffer<uint> fire_torch_ages : register(u18, space3);
// Two sets of three groups: the tasks, the runs.
RWStructuredBuffer<uint> fire_args : register(u9, space3);
// For the host's read-back. Wanted: also what did not fit.
static const uint COUNT_TRIANGLES_WANTED = 0u;
static const uint COUNT_CLUSTERS_WANTED = 1u;
static const uint COUNT_TASKS_WANTED = 2u;
static const uint COUNT_LEFT_OUT = 3u;  // slots without room
static const uint COUNT_TWINS = 4u;
static const uint COUNT_RUNS = 5u;
static const uint COUNT_TRIANGLES = 6u;
static const uint COUNT_CLUSTERS = 7u;
static const uint COUNT_BURNING = 8u;
// The watched placement (rt_fire_host.hpp FireBurnSpeed); a burn of 0: none.
static const uint COUNT_WATCHED_KEY = 9u;
static const uint COUNT_WATCHED_BURN = 10u;
static const uint COUNT_WATCHED_TIME = 11u;
static const uint COUNT_STOOD = 12u;  // torches in a fire's box that stood there before it
static const uint COUNTS = 13u;
RWStructuredBuffer<uint> fire_counts : register(u10, space3);
// A slot's patch: first light (NO_LIGHT: its hits give none), the scale (FirePackScale) and form << 16, the burn.
RWStructuredBuffer<uint4> fire_entries : register(u11, space3);
// NEE-AT's (rt_neeat_host.hpp NeeatResources).
RWStructuredBuffer<PolymorphicLightInfo> fire_lights : register(u12, space3);
RWStructuredBuffer<PolymorphicLightInfoEx> fire_lights_ex : register(u13, space3);
RWBuffer<uint> fire_current_to_past : register(u14, space3);
RWBuffer<uint> fire_past_to_current : register(u15, space3);
RWStructuredBuffer<uint> fire_burning : register(u16, space3);  // slots; room for all

uint DividedUp(uint count, uint size) { return count / size + ((count % size != 0u) ? 1u : 0u); }

float Determinant(float4 rows[3]) { return dot(rows[0].xyz, cross(rows[1].xyz, rows[2].xyz)); }

// Whether the torch's centre lies in the placement: in the mesh's box, both in the mesh's space.
bool HoldsTorch(FireSlot slot, float3 place) {
  const float4 rows[3] = slot.box_rows;
  const float3 from_origin = place - float3(rows[0].w, rows[1].w, rows[2].w);
  const float3 in_mesh = (cross(rows[1].xyz, rows[2].xyz) * from_origin.x + cross(rows[2].xyz, rows[0].xyz) * from_origin.y
                          + cross(rows[0].xyz, rows[1].xyz) * from_origin.z)
                         / Determinant(rows);
  return all(in_mesh >= slot.box_low) && all(in_mesh <= slot.box_high);
}

// F: the light a torch gives in all, as pi x radiance x area. Not positive where a value is not finite. (A real torch's,
// torch_falloff.hlsli, once a list brings them here: TORCH_FIT_LINEAR for the 1 / 12, TORCH_FIT_SMOOTH for the 1 / 30, and
// `falls_linearly` the kind's LIGHT_LINEAR bit alone.)
float3 TorchFlux(FireTorch torch) {
  static const float PI = 3.14159265f;
  const float3 flux = max(torch.colour, 0.f) * (4.f * PI * PI * torch.reach * torch.reach * ((torch.falls_linearly != 0u) ? 1.f / 12.f : 1.f / 30.f));
  return all(isfinite(torch.colour)) && all(isfinite(flux)) ? flux : -1.f;
}

void TriangleCorners(FireSlot slot, uint triangle_index, out float3 places[3], out float2 uvs[3]) {
  [unroll]
  for (uint index = 0u; index < 3u; ++index) {
    const FireCorner corner = FireCornerAt(slot, triangle_index, index);
    const float4 place = float4(corner.place, 1.f);
    places[index] = float3(dot(slot.rows[0], place), dot(slot.rows[1], place), dot(slot.rows[2], place));
    uvs[index] = corner.uv;
  }
}

// A part of the points of one half of a triangle's mean glow, FireWeight without its FireBurnFactor: the sum of all READ_PARTS is
// that half. That mean is what RTXPT's one read of its emission map is [NV: LBS:715-768], so that the list and the rays that meet
// the triangle carry the same light. One wide read does not give it here: our glow is a formula with cut-offs over several maps,
// and the formula of the maps' means is 0.4 to 1.4 times the formula's mean on the game's walls (test/tw_rt_fire).
// As many points as texels it covers, at the finest level, which the rays read too (rt_fire_hits.hlsli) [NV: Falcor's emissive
// triangles, EmissiveIntegrator.3d.slang:31-50, :140-161: one read of every texel touched]. A triangle at any place among the
// texels touches area + width + height + 1 of them on average. [OURS: at most FIRE_READS a turn, 2 x that for the mean; and not
// once at load as LightCollection.cpp:252-256: the fire map scrolls through the glow and the burn is an exponent in it, so no
// part of the mean is fixed. FIRE_AREA takes a half of it anew as often as the scroll asks for.]
// The points: the R2 sequence (Roberts 2018) folded into the triangle, going on from triangle to triangle, so that neighbours'
// errors cancel. Its steps are fractions of 2^32: exact at any index.
static const uint READ_PARTS = 4u;
float TriangleGlow(FireSlot slot, uint triangle_index, uint half_taken, uint part) {
  const float factor = FireBurnFactor(slot.form, slot.burn);
  if (!(factor > 0.f)) return 0.f;
  float3 places[3];
  float2 uvs[3];
  TriangleCorners(slot, triangle_index, places, uvs);
  const float4 texels = FireTexels(slot);
  const float4 edge1 = float4(uvs[1] - uvs[0], FireUv(slot.form, uvs[1] - uvs[0])) * texels;
  const float4 edge2 = float4(uvs[2] - uvs[0], FireUv(slot.form, uvs[2] - uvs[0])) * texels;
  const float4 size = max(max(edge1, edge2), 0.f) - min(min(edge1, edge2), 0.f);
  const float2 touched = 0.5f * abs(edge1.xz * edge2.yw - edge1.yw * edge2.xz) + size.xz + size.yw + 1.f;
  const uint reads = (uint)clamp(max(touched.x, touched.y), 1.f, (float)FIRE_READS);
  float sum = 0.f;
  for (uint read = part; read < reads; read += READ_PARTS) {
    const uint index = (triangle_index * 2u + half_taken) * FIRE_READS + read;
    float2 at = float2(uint2(0xC13FA9A9u, 0x91E10DA6u) * index >> 8u) / 16777216.f;
    if (at.x + at.y > 1.f) at = 1.f - at;
    const float2 uv = uvs[0] + (uvs[1] - uvs[0]) * at.x + (uvs[2] - uvs[0]) * at.y;
    sum += FireWeight(slot.form, FireRead(slot, uv, 0.f, 0.f, fire_time));
  }
  return sum / ((float)reads * factor);
}

// Last frame's run of the same placement [NV: LBC:709-713, :750-769; OURS: by its place in the table of kept placements, RTXPT
// asks the geometry]. Another number of triangles is another mesh: none, as NO_LIGHT in both.
FirePast PastRun(FireSlot slot) {
  FirePast past = {0u, 0u, NO_LIGHT, NO_LIGHT};
  if (fire_past_valid == 0u || slot.key == FIRE_NO_KEY) return past;
  const FirePast stored = fire_past[slot.key];
  if (stored.frame == fire_frame - 1u && stored.triangles == slot.triangles) past = stored;
  return past;
}

#if FIRE_MODE == FIRE_CLEAR
[numthreads(64, 1, 1)]
void main(uint id : SV_DispatchThreadID) {
  if (id < DividedUp(fire_slot_count, 32u)) fire_slot_bits[id] = 0u;
  if (id < DividedUp(fire_torch_count, 32u)) {
    fire_torch_bits[id] = 0u;
    fire_twin_bits[id] = 0u;
  }
  if (id < fire_torch_count) fire_torch_shares[id] = 0.f;
  if (id < COUNTS) fire_counts[id] = 0u;
  if (id < fire_slot_count) fire_entries[id] = uint4(NO_LIGHT, 0u, 0u, 0u);
}
#elif FIRE_MODE == FIRE_LIST
[numthreads(64, 1, 1)]
void main(uint id : SV_DispatchThreadID) {
  if (id >= fire_slot_count) return;
  const FireSlot slot = FireSlotAt(id);
  if (!(slot.burn > 0.f) || slot.form == FIRE_NONE || slot.triangles == 0u || !(abs(Determinant(slot.rows)) > 0.f)) return;
  uint place;
  InterlockedAdd(fire_counts[COUNT_BURNING], 1u, place);
  fire_burning[place] = id;
}
#elif FIRE_MODE == FIRE_MATCH
// A thread a torch, its loop over the slots: thousands of torches side by side, few slots burn.
// [OURS: a light that stood there before the fire is not the fire's. RTXPT's emitters have no torch beside them. A street torch
// or a brazier beside a wall lies in the box of a large house, and its light comes from its own flame, not from that house's
// walls. One first seen when the house already burns counts as the fire's: the game does not say whose it is.]
[numthreads(64, 1, 1)]
void main(uint id : SV_DispatchThreadID) {
  if (id >= fire_torch_count) return;
  const float3 place = FireTorchAt(id).place;
  const uint past = (fire_past_valid != 0u) ? fire_current_to_past[id] : NO_LIGHT;
  uint age = 0u;
  if (past < FIRE_TORCH_ROOM) {
    const uint stored = fire_torch_ages[(fire_frame - 1u) % 2u * FIRE_TORCH_ROOM + past];
    if (stored >> 8u == ((fire_frame - 1u) & 0xFFFFFFu)) age = stored & 0xFFu;
  }
  const bool stood = age >= FIRE_TORCH_STOOD;
  const uint burning = min(fire_counts[COUNT_BURNING], fire_slot_count);
  bool held = false;
  [loop]
  for (uint index = 0u; index < burning && !(held && stood); ++index) {
    const uint slot = fire_burning[index];
    if (!HoldsTorch(FireSlotAt(slot), place)) continue;
    held = true;
    if (!stood) InterlockedOr(fire_slot_bits[slot / 32u], 1u << (slot % 32u));
  }
  if (!held && !stood) ++age;
  fire_torch_ages[fire_frame % 2u * FIRE_TORCH_ROOM + id] = (fire_frame << 8u) | age;
  if (held && stood) InterlockedAdd(fire_counts[COUNT_STOOD], 1u);
  if (held && !stood) InterlockedOr(fire_torch_bits[id / 32u], 1u << (id % 32u));
}
#elif FIRE_MODE == FIRE_FIT
// One thread in the slots' order: a slot without room takes none, and a smaller one after it may still fit [NV: LBC:730-743].
[numthreads(1, 1, 1)]
void main() {
  const uint task_block = min(fire_task_block, MAX_TASKS);
  uint3 used = 0u;  // triangles, clusters, tasks
  uint3 wanted = 0u;
  uint runs = 0u;
  uint left_out = 0u;
  uint3 watched = uint3(FIRE_NO_KEY, 0u, asuint(fire_time));  // key, burn, time
  const uint words = DividedUp(fire_slot_count, 32u);
  [loop]
  for (uint word = 0u; word < words; ++word) {
    uint bits = fire_slot_bits[word];
    [loop]
    while (bits != 0u) {
      const uint index = word * 32u + firstbitlow(bits);
      bits &= bits - 1u;
      const FireSlot slot = FireSlotAt(index);
      if (slot.form == FIRE_MESH && slot.key != FIRE_NO_KEY && ((fire_watched == FIRE_NO_KEY) ? (slot.burn > fire_watched_above && (watched.y == 0u || slot.burn < asfloat(watched.y))) : (slot.key == fire_watched))) {
        watched.xy = uint2(slot.key, asuint(slot.burn));
      }
      uint3 needs = uint3(slot.triangles, 0u, DividedUp(slot.triangles, TASK_TRIANGLES));
#if POLYLIGHT_LIGHT_CLUSTER
      if (slot.triangles > UNCLUSTERED_TRIANGLES) needs.y = DividedUp(slot.triangles, CLUSTER_TRIANGLES);
#endif
      wanted = min(wanted + min(needs, WANTED_CAP), WANTED_CAP);
      if (any(needs > uint3(fire_block, fire_cluster_block, task_block) - used)) {
        ++left_out;
        continue;
      }
      FireRun run;
      run.slot = index;
      run.triangles = slot.triangles;
      run.first = fire_first + used.x;
      run.cluster = (needs.y != 0u) ? fire_cluster_first + used.y : NO_LIGHT;
      run.task = used.z;
      run.area = 0.f;
      run.scale = 0.f;
      fire_runs[runs] = run;
      [loop]
      for (uint task = 0u; task < needs.z; ++task) fire_tasks[used.z + task] = uint2(runs, task * TASK_TRIANGLES);
      ++runs;
      used += needs;
    }
  }
  fire_counts[COUNT_TRIANGLES_WANTED] = wanted.x;
  fire_counts[COUNT_CLUSTERS_WANTED] = wanted.y;
  fire_counts[COUNT_TASKS_WANTED] = wanted.z;
  fire_counts[COUNT_LEFT_OUT] = left_out;
  fire_counts[COUNT_RUNS] = runs;
  fire_counts[COUNT_TRIANGLES] = used.x;
  fire_counts[COUNT_CLUSTERS] = used.y;
  fire_counts[COUNT_WATCHED_KEY] = watched.x;
  fire_counts[COUNT_WATCHED_BURN] = watched.y;
  fire_counts[COUNT_WATCHED_TIME] = watched.z;
  // Never more groups than the tasks' room, whatever the numbers above.
  fire_args[0] = min(used.z, task_block);
  fire_args[1] = 1u;
  fire_args[2] = 1u;
  fire_args[3] = min(DividedUp(runs, 64u), DividedUp(task_block, 64u));
  fire_args[4] = 1u;
  fire_args[5] = 1u;
}
#elif FIRE_MODE == FIRE_AREA
groupshared uint due_count;
groupshared uint due_halves[TASK_TRIANGLES * 2u];  // in any order: the triangle, its half in bit 8
groupshared float glow_parts[TASK_TRIANGLES * 2u * READ_PARTS];
groupshared float2 task_halves[TASK_TRIANGLES];
groupshared float task_areas[TASK_TRIANGLES];

// A triangle has its turn, one half of its mean, whenever the fire map has scrolled another twelfth of its height, or after
// FIRE_TURN_SECONDS: so the older half is at most a sixth of it behind, whatever the frames' lengths (test/tw_rt_fire (m): with a
// sixth a turn a wall of small triangles was 6 % too bright while a flame scrolled off a few of them). By the scroll itself, no count of frames: long and short frames in turn would give one
// half every turn. Where one frame scrolls further, or in a run without a past, both halves are new: one of them in each frame
// makes a wall of tiny triangles flicker, and those need few points. All others keep last frame's. The burn's own factor is this
// frame's for all.
[numthreads(64, 1, 1)]
void main(uint group : SV_GroupID, uint lane : SV_GroupThreadID) {
  const uint2 task = fire_tasks[group];
  const FireRun run = fire_runs[task.x];
  const FireSlot slot = FireSlotAt(run.slot);
  const uint count = min(run.triangles - task.y, TASK_TRIANGLES);
  const uint past = PastRun(slot).first;
  const uint past_means = past - fire_past_first + task.y;
  const float factor = 0.5f * max(FireBurnFactor(slot.form, slot.burn), 0.f);
  if (lane == 0u) due_count = 0u;
  GroupMemoryBarrierWithGroupSync();
  for (uint index = lane; index < count; index += 64u) {
    float3 places[3];
    float2 uvs[3];
    TriangleCorners(slot, task.y + index, places, uvs);
    task_areas[index] = FireStoredArea(places) * factor;
    const float2 edge1 = FireUv(slot.form, uvs[1] - uvs[0]);
    const float2 edge2 = FireUv(slot.form, uvs[2] - uvs[0]);
    const float width = max(max(edge1.x, edge2.x), 0.f) - min(min(edge1.x, edge2.x), 0.f);
    const float height = 0.5f * abs(edge1.x * edge2.y - edge1.y * edge2.x) / max(width, 1e-9f);
    const float pace = min(height / 12.f, FIRE_SCROLL * FIRE_TURN_SECONDS);
    // Neighbours' turns fall on different frames.
    const float offset = frac((float)(task.y + index) * 0.618034f);
    const float turn = floor(FIRE_SCROLL * fire_time / pace + offset);
    const bool kept = past != NO_LIGHT && FIRE_SCROLL * abs(fire_time - fire_past_time) <= pace;
    if (kept) {
      task_halves[index] = fire_past_means[past_means + index];
      if (turn == floor(FIRE_SCROLL * fire_past_time / pace + offset)) continue;
    }
    uint place;
    InterlockedAdd(due_count, kept ? 1u : 2u, place);
    due_halves[place] = index | (((uint)turn % 2u) << 8u);
    if (!kept) due_halves[place + 1u] = due_halves[place] ^ (1u << 8u);
  }
  GroupMemoryBarrierWithGroupSync();
  for (uint part = lane; part < due_count * READ_PARTS; part += 64u) {
    const uint due = due_halves[part / READ_PARTS];
    glow_parts[part] = TriangleGlow(slot, task.y + (due & 0xFFu), due >> 8u, part % READ_PARTS);
  }
  GroupMemoryBarrierWithGroupSync();
  for (uint taken = lane; taken < due_count; taken += 64u) {
    const uint due = due_halves[taken];
    float glow = 0.f;
    for (uint summed = 0u; summed < READ_PARTS; ++summed) glow += glow_parts[taken * READ_PARTS + summed];
    if (due >> 8u == 0u) task_halves[due & 0xFFu].x = glow;
    else task_halves[due & 0xFFu].y = glow;
  }
  GroupMemoryBarrierWithGroupSync();
  for (uint stored = lane; stored < count; stored += 64u) {
    fire_means[run.first - fire_first + task.y + stored] = task_halves[stored];
    task_areas[stored] *= task_halves[stored].x + task_halves[stored].y;
  }
  GroupMemoryBarrierWithGroupSync();
  if (lane != 0u) return;
  float area = 0.f;
  for (uint added = 0u; added < count; ++added) area += task_areas[added];
  fire_task_areas[group] = area;
}
#elif FIRE_MODE == FIRE_SUM
[numthreads(64, 1, 1)]
void main(uint id : SV_DispatchThreadID) {
  if (id >= fire_counts[COUNT_RUNS]) return;
  const FireRun run = fire_runs[id];
  const uint tasks = DividedUp(run.triangles, TASK_TRIANGLES);
  float area = 0.f;
  [loop]
  for (uint task = 0u; task < tasks; ++task) area += fire_task_areas[run.task + task];
  fire_runs[id].area = area;
}
#elif FIRE_MODE == FIRE_TWIN
[numthreads(64, 1, 1)]
void main(uint id : SV_DispatchThreadID) {
  if (id >= fire_torch_count || (fire_torch_bits[id / 32u] & (1u << (id % 32u))) == 0u) return;
  const FireTorch torch = FireTorchAt(id);
  if (any(TorchFlux(torch) < 0.f)) return;
  const uint runs = fire_counts[COUNT_RUNS];
  float area = 0.f;
  float alight = 0.f;
  [loop]
  for (uint run = 0u; run < runs; ++run) {
    const FireSlot slot = FireSlotAt(fire_runs[run].slot);
    if (!HoldsTorch(slot, torch.place)) continue;
    area += fire_runs[run].area;
    alight += fire_runs[run].area * FireAlight(slot.burn);
  }
  if (!(alight > 0.f)) return;
  fire_torch_shares[id] = float2(alight, 1.f) * (FireReach(area) / area);
  InterlockedOr(fire_twin_bits[id / 32u], 1u << (id % 32u));
  InterlockedAdd(fire_counts[COUNT_TWINS], 1u);
}
#elif FIRE_MODE == FIRE_SCALE
[numthreads(64, 1, 1)]
void main(uint id : SV_DispatchThreadID) {
  if (id >= fire_counts[COUNT_RUNS]) return;
  const FireSlot slot = FireSlotAt(fire_runs[id].slot);
  float3 scale = 0.f;
  const uint words = DividedUp(fire_torch_count, 32u);
  [loop]
  for (uint word = 0u; word < words; ++word) {
    uint bits = fire_twin_bits[word];
    [loop]
    while (bits != 0u) {
      const uint index = word * 32u + firstbitlow(bits);
      bits &= bits - 1u;
      const FireTorch torch = FireTorchAt(index);
      if (HoldsTorch(slot, torch.place)) scale += TorchFlux(torch) * (fire_torch_shares[index].y / 3.14159265f);
    }
  }
  fire_runs[id].scale = FireUnpackScale(FirePackScale(scale * FireAlight(slot.burn)));
}
#elif FIRE_MODE == FIRE_WRITE
[numthreads(64, 1, 1)]
void main(uint group : SV_GroupID, uint lane : SV_GroupThreadID) {
  const uint2 task = fire_tasks[group];
  const FireRun run = fire_runs[task.x];
  const FireSlot slot = FireSlotAt(run.slot);
  const uint end = min(run.triangles, task.y + TASK_TRIANGLES);
  const float3 radiance = 0.5f * max(FireBurnFactor(slot.form, slot.burn), 0.f) * run.scale;
  const FirePast past_run = PastRun(slot);
  for (uint index = task.y + lane; index < end; index += 64u) {
    float3 places[3];
    float2 uvs[3];
    TriangleCorners(slot, index, places, uvs);
    const uint light = run.first + index;
    // The light, and its place in its cluster: ProcessClusters makes both final [NV: LBS:798-818].
    PolymorphicLightInfoFull record = FirePackTriangle(places, Determinant(slot.rows) < 0.f, dot(fire_means[light - fire_first], 1.f) * radiance);
    const uint in_cluster = index % CLUSTER_TRIANGLES;
    const uint cluster = run.cluster + index / CLUSTER_TRIANGLES;
    const uint cluster_lights = min(CLUSTER_TRIANGLES, run.triangles - (index - in_cluster));
    if (run.cluster != NO_LIGHT) record.Extended.ClusterIndexAndCount = PolymorphicLightInfoEx::PackClusterIndexAndCount(cluster, cluster_lights);
    fire_lights[light] = record.Base;
    fire_lights_ex[light] = record.Extended;
    // Votes carry over between the two frames' runs [NV: LBS:820-830].
    const uint past = (past_run.first != NO_LIGHT) ? past_run.first + index : NO_LIGHT;
    fire_current_to_past[light] = past;
    if (past != NO_LIGHT) fire_past_to_current[past] = light;
#if POLYLIGHT_LIGHT_CLUSTER
    if (run.cluster == NO_LIGHT || in_cluster != 0u) continue;
    // A cluster's first triangle writes it [NV: LBS:832-857].
    LightCluster first_form = (LightCluster)0;
    first_form.IndexFrom = light;
    first_form.IndexCount = cluster_lights;
    const PolymorphicLightInfoFull cluster_record = first_form.Store();
    fire_lights[cluster] = cluster_record.Base;
    fire_lights_ex[cluster] = cluster_record.Extended;
    const uint past_cluster = (past_run.cluster != NO_LIGHT) ? past_run.cluster + index / CLUSTER_TRIANGLES : NO_LIGHT;
    fire_current_to_past[cluster] = past_cluster;
    if (past_cluster != NO_LIGHT) fire_past_to_current[past_cluster] = cluster;
#endif
  }
}
#elif FIRE_MODE == FIRE_FILL
// RTXPT's blocks have no unused places, its processor knows their sizes; black triangles it keeps too [NV: LBC:1182].
[numthreads(64, 1, 1)]
void main(uint id : SV_DispatchThreadID) {
  if (id >= fire_block + fire_cluster_block) return;
  const bool is_cluster = id >= fire_block;
  const uint place = is_cluster ? id - fire_block : id;
  if (place < fire_counts[is_cluster ? COUNT_CLUSTERS : COUNT_TRIANGLES]) return;
  const float3 corners[3] = {float3(0.f, 0.f, 0.f), float3(0.f, 0.f, 0.f), float3(0.f, 0.f, 0.f)};
  PolymorphicLightInfoFull record = FirePackTriangle(corners, false, 0.f);
#if POLYLIGHT_LIGHT_CLUSTER
  if (is_cluster) {
    // Of one light, and that of the last place: under four lights ProcessClusters switches it off [NV: LBS:1112-1114].
    LightCluster unused = (LightCluster)0;
    unused.IndexFrom = fire_first + fire_block - 1u;
    unused.IndexCount = 1u;
    record = unused.Store();
  }
#endif
  const uint light = (is_cluster ? fire_cluster_first : fire_first) + place;
  fire_lights[light] = record.Base;
  fire_lights_ex[light] = record.Extended;
  fire_current_to_past[light] = NO_LIGHT;
}
#elif FIRE_MODE == FIRE_PATCH
[numthreads(64, 1, 1)]
void main(uint id : SV_DispatchThreadID) {
  if (id >= fire_counts[COUNT_RUNS]) return;
  const FireRun run = fire_runs[id];
  const FireSlot slot = FireSlotAt(run.slot);
  if (slot.key != FIRE_NO_KEY) {
    const FirePast now = {fire_frame, run.triangles, run.first, run.cluster};
    fire_past[slot.key] = now;
  }
  if (!any(run.scale > 0.f)) return;
  const uint2 scale = FirePackScale(run.scale);
  fire_entries[run.slot] = uint4(run.first, scale.x, scale.y | (slot.form << 16u), asuint(slot.burn));
}
#endif
