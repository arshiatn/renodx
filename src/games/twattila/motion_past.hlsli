/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Object motion for a host with Shaders::past_compute_shader (object_motion.hpp; Attila): every moving draw says whether
// its motion is known (motion.hlsli MOTION_WORD), and a rigid object's past is found by its place, every frame. The
// generated motion shaders are the shared ones (motion_*.vs, motion_draw_*.vs), each included after this file by its
// `_past` version.
// The past by place (OP-140): the D3D11 stream names no object from one frame to the next. RTX Remix pairs by the same rule, the
// same mesh and place first, then the nearest one [NV: rtx_draw_call_tracker.cpp:232-345, :651-801]; here with a predicted
// place [Ouellette, Xu, Bodenschatz 2006, doi 10.1007/s00348-005-0068-7]. Different from both: the reach, the guesses, the
// axes, and no answer at a tie. A record per object (MOTION_RECORD_TEXELS): its rows, mesh, whether its past was its own (trusted) and its
// velocity per second. A trusted record is looked for where its velocity puts it now, and by a second entry where it
// stood; one that is not trusted only where it stood. motion_past.cs finishes the frame's records after the draws: two
// objects that ask for one record have both drawn with it by then, so the one that loses it has that frame's motion wrong,
// once [OURS: a claim before the draws would need every object's place a pass earlier, which the game does not give].
#ifndef SRC_GAMES_TWATTILA_MOTION_PAST_HLSLI_
#define SRC_GAMES_TWATTILA_MOTION_PAST_HLSLI_

#define MOTION_PAST
#include "./motion.hlsli"

// The look-up's numbers [OURS, measured in the design's simulation], metres x PlacementScale: how far from where it was
// looked for an object may be (under half of 0.2 m, the closest equal objects of the bars), how far one without a past
// looks for what nobody took, what counts as one place, and a row element's difference that counts as equal where a record is looked for
// (never for whether an object stands: MotionStands).
static const float MOTION_OWN = 0.08f;
static const float MOTION_WIDE = 2.5f;
static const float MOTION_TIE = 0.001f;
static const float MOTION_EQUAL = 1e-4f;
static const float MOTION_CELL = 0.5f;
static const uint MOTION_GUESSES = 4u;
// A list is never walked further than this [OURS: thousands of equal objects in one cell walk it for each other, and a draw or
// dispatch that outlasts the GPU's timeout (2 s) loses the device. No scene of the bars comes near: their lists are at
// most 64 long and, of the untaken ones, 128; 131,072 equal objects a metre apart in all directions reach 5 and 48
// (tw_motion_rigid)]. A walk cut short is counted (motion_past.cs COUNT_CUT).
static const uint MOTION_LIST_STEPS = 1024u;
static bool motion_walk_cut = false;
// How long the axes of the campaign map's sky are (the engine's own size of it), and how far their square may be off, 0.01 units of
// the length (MotionPastRigidPlacement).
static const float MOTION_SKY_AXIS = 37.5f;
static const float MOTION_SKY_AXIS_REACH = 0.75f;

// A record: rows 0-2, (mesh key, MOTION_TRUSTED, its draw's slot, guesses), (velocity per second, 0), and its guesses' velocities.
static const uint MOTION_RECORD_TEXELS = 9u;
static const uint MOTION_TRUSTED = 1u;

// Last frame's records and the lists of their places: a cell's first entry + 1 (0: none), an entry's next + 1; entry 2 x
// record: the record where it stood, + 1: where its velocity puts it now.
Buffer<uint> motion_past_cells : register(t14);
Buffer<uint> motion_past_next : register(t15);
Buffer<uint4> motion_past_records : register(t16);

struct MotionPast
{
  uint record;   // its record + 1, 0: none
  float from;    // how far the object is from where that record was looked for
  float4 rows[3];
  float3 velocity;
};

bool MotionSameRows(float4 a[3], float4 b[3])
{
  return all(abs(a[0] - b[0]) <= MOTION_EQUAL) && all(abs(a[1] - b[1]) <= MOTION_EQUAL) && all(abs(a[2] - b[2]) <= MOTION_EQUAL);
}

// Whether an object stands: last frame's rows, the same bits. What moves a little (a hull that turns 0.3 degrees a second) changes no
// element by MOTION_EQUAL a frame, and its bow moves a quarter of a pixel (tw_motion_rigid T-SLOW).
bool MotionStands(float4 past_rows[3], float4 rows[3])
{
  return all(asuint(past_rows[0]) == asuint(rows[0])) && all(asuint(past_rows[1]) == asuint(rows[1])) && all(asuint(past_rows[2]) == asuint(rows[2]));
}

float3 MotionPlace(float4 rows[3])
{
  return float3(rows[0].w, rows[1].w, rows[2].w);
}

// How far the axes turned (or grew) between two rows, 0 to 2.
float MotionTurn(float4 a[3], float4 b[3])
{
  const float apart = dot(a[0].xyz - b[0].xyz, a[0].xyz - b[0].xyz) + dot(a[1].xyz - b[1].xyz, a[1].xyz - b[1].xyz)
                      + dot(a[2].xyz - b[2].xyz, a[2].xyz - b[2].xyz);
  const float size = max(dot(a[0].xyz, a[0].xyz) + dot(a[1].xyz, a[1].xyz) + dot(a[2].xyz, a[2].xyz),
                         dot(b[0].xyz, b[0].xyz) + dot(b[1].xyz, b[1].xyz) + dot(b[2].xyz, b[2].xyz));
  return (size > 0.f) ? sqrt(apart / size) : 0.f;
}

// The one cost of every claim on a record: 15 bits (a step of 0.08 mm), the most that can come the wide reach + 2 x the own.
uint MotionCost(float move, float turned, float scale)
{
  return min(32767u, (uint)((move + MOTION_OWN * scale * turned) / ((MOTION_WIDE + 2.f * MOTION_OWN) * scale) * 32767.f));
}

// A cell of a mesh's places in a list head of `last` + 1 (a power of two): MurmurHash3's finalizer over the mix.
uint MotionCell(int3 cell, uint mesh, uint last)
{
  uint hash = (asuint(cell.x) * 73856093u) ^ (asuint(cell.y) * 19349663u) ^ (asuint(cell.z) * 83492791u) ^ (mesh * 2654435761u);
  hash = (hash ^ (hash >> 16)) * 0x85EBCA6Bu;
  hash = (hash ^ (hash >> 13)) * 0xC2B2AE35u;
  return (hash ^ (hash >> 16)) & last;
}

// A place whose cells are whole numbers a float can step through (a broken transform is not: no cell of it is looked at).
bool MotionPlaceUsable(float3 place, float size)
{
  return all(isfinite(place)) && all(abs(place) < size * 8388608.f);
}

// The records of one kind near the object (`kind` below), walked once more where the nearest one alone does not decide:
// the least turned of those within `limit`, if it turned at most half as much as the next that is not its twin.
static const uint MOTION_AHEAD = 0u;
static const uint MOTION_START = 1u;

void MotionReadRecord(uint record, out float4 rows[3], out uint4 state, out float3 velocity)
{
  const uint first = record * MOTION_RECORD_TEXELS;
  rows[0] = asfloat(motion_past_records[first]);
  rows[1] = asfloat(motion_past_records[first + 1u]);
  rows[2] = asfloat(motion_past_records[first + 2u]);
  state = motion_past_records[first + 3u];
  velocity = asfloat(motion_past_records[first + 4u].xyz);
}

MotionPast MotionNoPast(float4 rows[3])
{
  MotionPast none;
  none.record = 0u;
  none.from = 0.f;
  none.rows = rows;
  none.velocity = 0.f;
  return none;
}

MotionPast MotionLeastTurned(float4 rows[3], uint mesh, uint last, float time, float scale, uint kind, float limit)
{
  MotionPast best = MotionNoPast(rows);
  float least = 3.f;
  float rival = 3.f;
  const float3 place = MotionPlace(rows);
  const float size = MOTION_CELL * scale;
  const int3 low = int3(floor((place - MOTION_OWN * scale) / size));
  const int3 high = int3(floor((place + MOTION_OWN * scale) / size));
  [loop]
  for (uint corner = 0u; corner < 8u; ++corner) {
    const int3 offset = int3(corner & 1u, (corner >> 1) & 1u, corner >> 2);
    if (any(low + offset > high)) continue;
    uint entry = motion_past_cells[MotionCell(low + offset, mesh, last)];
    [loop]
    for (uint steps = 0u; entry != 0u && steps < MOTION_LIST_STEPS; ++steps) {
      float4 past_rows[3];
      uint4 state;
      float3 velocity;
      const uint record = (entry - 1u) >> 1;
      entry = motion_past_next[entry - 1u];
      MotionReadRecord(record, past_rows, state, velocity);
      const bool mover = any(velocity != 0.f);
      if (state.x != mesh || state.y != MOTION_TRUSTED || mover != (kind == MOTION_AHEAD)) continue;
      const float from = distance(MotionPlace(past_rows) + velocity * time, place);
      if (from >= limit || from >= MOTION_OWN * scale) continue;
      const float turned = MotionTurn(past_rows, rows);
      const bool twin = best.record != 0u && MotionSameRows(past_rows, best.rows);
      if (best.record == 0u || turned < least) {
        if (best.record != 0u && !twin) rival = least;
        least = turned;
        best.record = record + 1u;
        best.from = from;
        best.rows = past_rows;
        best.velocity = velocity;
      } else if (!twin) {
        rival = min(rival, turned);
      }
    }
  }
  if (rival < 3.f && !(rival > MOTION_EQUAL && least <= 0.5f * rival)) return MotionNoPast(rows);
  return best;
}

// Last frame's record of the object at `rows` (its mesh, the frame's `time` since last frame), or none: one that stood with
// the same rows; else the one whose velocity leads here (MOTION_OWN); else a moving one that stopped (the same rows);
// else one that stood still within MOTION_OWN (a start). Where several are as near as the nearest (twice its distance, or
// one place), their axes decide, else none does. The draws and motion_past.cs ask this and nothing else decides.
MotionPast MotionOwnPast(float4 rows[3], uint mesh, uint last, float time, float scale)
{
  const MotionPast none = MotionNoPast(rows);
  const float3 place = MotionPlace(rows);
  const float size = MOTION_CELL * scale;
  if (!MotionPlaceUsable(place, size)) return none;
  const float own = MOTION_OWN * scale;
  // The nearest by kind, and the next one's distance that is no twin of it.
  MotionPast ahead = none;
  MotionPast start = none;
  MotionPast stopped = none;
  ahead.from = own;
  start.from = own;
  float ahead_next = own;
  float start_next = own;
  const int3 low = int3(floor((place - own) / size));
  const int3 high = int3(floor((place + own) / size));
  [loop]
  for (uint corner = 0u; corner < 8u; ++corner) {
    const int3 offset = int3(corner & 1u, (corner >> 1) & 1u, corner >> 2);
    if (any(low + offset > high)) continue;
    uint entry = motion_past_cells[MotionCell(low + offset, mesh, last)];
    [loop]
    for (uint steps = 0u; entry != 0u && steps < MOTION_LIST_STEPS; ++steps) {
      MotionPast past = none;
      uint4 state;
      past.record = ((entry - 1u) >> 1) + 1u;
      entry = motion_past_next[entry - 1u];
      MotionReadRecord(past.record - 1u, past.rows, state, past.velocity);
      if (state.x != mesh) continue;
      const bool trusted = state.y == MOTION_TRUSTED;
      const bool mover = trusted && any(past.velocity != 0.f);
      const bool same = MotionSameRows(past.rows, rows);
      if (same && !mover) return past;
      if (same) stopped = past;
      if (!trusted) continue;
      past.from = distance(MotionPlace(past.rows) + past.velocity * time, place);
      if (mover) {
        if (past.from < ahead.from) {
          if (ahead.record != 0u && !MotionSameRows(past.rows, ahead.rows)) ahead_next = ahead.from;
          ahead = past;
        } else if (past.from < ahead_next && !MotionSameRows(past.rows, ahead.rows)) {
          ahead_next = past.from;
        }
      } else {
        if (past.from < start.from) {
          if (start.record != 0u && !MotionSameRows(past.rows, start.rows)) start_next = start.from;
          start = past;
        } else if (past.from < start_next && !MotionSameRows(past.rows, start.rows)) {
          start_next = past.from;
        }
      }
    }
    if (entry != 0u) motion_walk_cut = true;
  }
  const float tie = MOTION_TIE * scale;
  if (ahead.record != 0u) {
    const float limit = max(2.f * ahead.from, tie);
    if (ahead_next >= min(limit, own)) return ahead;
    ahead = MotionLeastTurned(rows, mesh, last, time, scale, MOTION_AHEAD, limit);
    if (ahead.record != 0u) return ahead;
  }
  if (stopped.record != 0u) {
    stopped.from = 0.f;
    return stopped;
  }
  if (start.record != 0u) {
    const float limit = max(2.f * start.from, tie);
    if (start_next >= min(limit, own)) return start;
    return MotionLeastTurned(rows, mesh, last, time, scale, MOTION_START, limit);
  }
  return none;
}

// The draw's word: whether this vertex's past is known (the draw's own, motion_unit.y, else its look-up's answer), and the
// time its past is drawn at: without one this frame's, so its motion is the camera's. A rigid object that only its rows
// move and whose rows are last frame's (`motion_stands`) writes no motion at all, depth 0: the camera's path, which is exactly 0 under
// a still camera, is its own [OURS: NVIDIA's samples write every object's own motion (Donut motion_vectors_ps.hlsl, RTXDI
// GetMotionVector). Ruling V2: Attila's battles are fought ~900 m from the origin, where an object's own two sums round differently
// with each frame's jitter and give a standing object a motion under a still camera; the readers' camera motion from the eye gives it 0].
static bool motion_known = (motion_unit.y != 0u);
static bool motion_stands = false;
static float4 motion_draw_times = motion_times;

#define MOTION_WORD(clip) if (!motion_known) clip.z = -clip.z
#define MOTION_STORED_DEPTH(clip, depth) (((clip).z < 0.f) ? -(depth) : (((clip).z == 0.f) ? 0.f : (depth)))

// The motion's sums, from the eye, as NVIDIA takes its cameras' (Streamline sl_matrix_helpers.h:135-170) and its places
// [NV: NRD-Sample NRDSample.cpp:34 CAMERA_RELATIVE: the sample's places are the camera's, its GetMotion (Shared.hlsli:329)
// takes them]. Absolute places would not do here: Attila's battles are fought 900 m from the origin (a recording's eye:
// -812.8, 92.4, 424.2), where such a sum is rounded by up to 6e-5 m a term: 15 to 19 % of a surface 3 to 30 m away
// above 1e-2 pixels and up to 0.096 (the bar: 0.1 %), 11 to 19 % with the same jitter in both frames' rows; from the eye none, up to
// 7.5e-4 (tw_motion_rigid T-FAR).
// So the eye comes off a place first (exact for two floats that near; off a rigid object's rows before its vertex is placed), and the
// rows' last elements are what they give at the eye (object_motion.hpp, in double).
float4 MotionClip(float4 rows[4], float4 from_eye)
{
  // precise: both frames' sums alike, so what stands under a still camera gives 0.
  precise const float4 clip = float4(dot(from_eye, rows[0]), dot(from_eye, rows[1]), dot(from_eye, rows[2]), dot(from_eye, rows[3]));
  return clip;
}

float4 MotionFromEye(float4 world)
{
  return float4(world.xyz - motion_eye.xyz * world.w, world.w);
}

void MotionRowsFromEye(inout float4 rows[3])
{
  rows[0].w -= motion_eye.x;
  rows[1].w -= motion_eye.y;
  rows[2].w -= motion_eye.z;
}

// Last frame's clip position beside this frame's as the game drew it (`now`: x and y in render pixels by `scale`, the game's
// sum and its rounding in it): on the screen as far from `now` as the two sums from the eye are apart after their divides, as
// NRD-Sample's GetMotion takes both screen positions of one point (Shared.hlsli:329-345); so the game's rounding, divided by its
// own w, leaves the motion (tw_motion_rigid T-FAR). Where nothing moved the two sums are equal and it is exactly `now` [OURS: w
// is the game's plus the sums' difference, so the pixel's divide of the interpolated x and y and its test of last frame's camera
// plane (w <= 0: no motion, dxbc.hpp's `lt`) take last frame's w]. z: how much further from the camera the point was, its view depth
// (clip w) last frame less this one's [NV: NRD-Sample RaytracingShared.hlsli GetMotion; RTXDI FullSample GBufferHelpers.hlsli:58], the
// difference made here and not in the pixel, so that it keeps its digits far away and is 0 where nothing moves.
float4 MotionBefore(float4 now, float2 scale, float4 from_eye, float4 previous_from_eye)
{
  precise const float4 previous = MotionClip(motion_previous, previous_from_eye);
  precise const float4 current = MotionClip(motion_current, from_eye);
  precise const float further = previous.w - current.w;
  precise const float w = now.w + further;
  precise const float2 moved = (previous.xy / previous.w - current.xy / current.w) * scale;
  return float4(now.xy * (w / now.w) + moved * w, further, w);
}

void MotionSetKnown(bool known)
{
  motion_known = known;
  if (!known) motion_draw_times.x = motion_times.y;
}

bool MotionPastPlacement(float4 rows[3], out float4 previous[3], out uint4 previous_bones)
{
  MotionSetKnown(MotionPreviousPlacement(rows, previous, previous_bones));
  return motion_known;
}

// How far last frame's anchor in placement `slot` lies from `anchor`, squared.
float MotionAnchorApart(uint slot, float3 anchor)
{
  const float3 offset = asfloat(uint3(motion_previous_placements[slot * 4u].w, motion_previous_placements[slot * 4u + 1u].w,
                                      motion_previous_placements[slot * 4u + 2u].w)) - anchor;
  return dot(offset, offset);
}

// Last frame's world position of this draw's `vertex`: the record (motion_capture_past.ps: one a draw) of the same mesh's
// anchor nearest this frame's, within PLACEMENT_REACH. NVIDIA keeps a deforming mesh's last positions by vertex in each
// instance (RTXPT DonutGeometryHelpers.hlsli:169-174, Falcor Skinning.slang:126-131) and takes the camera's motion where an
// object has none of its own (DLSS PG 3.6.1.1 p18). So "not known" wherever the answer may be another sheet's: the anchor's
// cell was full (a record nearer than the one found may have been left out of it), or another record within twice the nearest
// one's distance or MOTION_TIE has another point for this vertex (equal sheets side by side, ropes from one pin; a sheet drawn
// twice in a frame has the same points twice and is no rival) [OURS: the anchor is found by its place, the D3D11 stream names
// no sheet; the rival rule is 3.3's one(list), "others with other rows", inside the table's reach; d_motion.md 3.4 is the full
// form]. The campaign map: none, as MotionPreviousPlacement has always answered there (its record's counts left out).
bool MotionDeformedPast(uint vertex, out float4 previous_world)
{
  previous_world = 0.f;
  if (motion_unit.y == 0u || motion_unit.z != 0u) return false;
  const float3 anchor = motion_anchors[motion_unit.w].xyz;
  const uint first = PlacementCell(int2(floor(anchor.xz / PLACEMENT_CELL)), motion_unit.x) * PLACEMENT_SLOTS;
  if (motion_previous_keys[first + PLACEMENT_SLOTS - 1u] != 0u) return false;
  const float reach_squared = PLACEMENT_REACH * PLACEMENT_REACH;
  float nearest = reach_squared;  // squared, as the limit below
  uint4 record = 0u;              // (mesh key, first position, positions, anchor vertex); positions 0: none found
  uint slot;
  [loop]
  for (slot = first; slot < first + PLACEMENT_SLOTS && motion_previous_keys[slot] != 0u; ++slot) {
    const uint4 extra = motion_previous_placements[slot * 4u + 3u];
    if (extra.x != motion_unit.x) continue;
    const float apart = MotionAnchorApart(slot, anchor);
    if (apart < nearest) {
      nearest = apart;
      record = extra;
    }
  }
  if (vertex >= record.z) return false;
  previous_world = motion_previous_positions[record.y + vertex];
  const float limit = min(max(4.f * nearest, MOTION_TIE * MOTION_TIE), reach_squared);
  [loop]
  for (slot = first; slot < first + PLACEMENT_SLOTS && motion_previous_keys[slot] != 0u; ++slot) {
    const uint4 extra = motion_previous_placements[slot * 4u + 3u];
    if (extra.x != motion_unit.x || extra.y == record.y || MotionAnchorApart(slot, anchor) >= limit) continue;
    if (vertex >= extra.z || any(asuint(motion_previous_positions[extra.y + vertex]) != asuint(previous_world))) return false;
  }
  return true;
}

bool MotionPastDeformed(uint vertex, out float4 previous_world)
{
  MotionSetKnown(MotionDeformedPast(vertex, previous_world));
  return motion_known;
}

bool MotionPastRigidPlacement(float4 rows[3], out float4 previous[3])
{
  previous = rows;
  // The campaign map's sky: a rigid mesh that hangs at a fixed step from the eye, so that only a turn of the camera moves it: its place
  // last frame is as far from last frame's eye [NV: RTX Remix a437ee8 geometry_resolver.slangh:161 calcMotionVectorForRayMiss, a
  // direction's motion; RtxOptions.md rtx.skyBoxGeometries, a sky's meshes named by a mark, "no parallax"]. [OURS OP-577: the mark is the
  // length of all three axes, on the campaign map only (motion_unit.z): the D3D11 stream names no sky, NVIDIA's list of meshes would be
  // filled by hand for each map, and its automatic signs are off by default because they take things of the world for a sky; no other
  // of the 915,158 rigid rows of 27 recorded frames, 2 of them the campaign's, has it (tw_motion_rigid T-SKY)]. By its place it was
  // lost where the camera travels more than MOTION_WIDE a frame or changes its speed by more than MOTION_OWN, and had the motion of a
  // dome that stands in the world.
  const float3 lengths = rows[0].xyz * rows[0].xyz + rows[1].xyz * rows[1].xyz + rows[2].xyz * rows[2].xyz;  // each axis' length, squared
  [branch] if (motion_unit.y != 0u && motion_unit.z != 0u && all(abs(lengths - MOTION_SKY_AXIS * MOTION_SKY_AXIS) < MOTION_SKY_AXIS_REACH)) {
    const float3 carried = motion_previous_eye.xyz - motion_eye.xyz;
    previous[0].w += carried.x;
    previous[1].w += carried.y;
    previous[2].w += carried.z;
    MotionSetKnown(true);
    motion_stands = all(carried == 0.f);
    return true;
  }
  if (motion_unit.y != 0u) {
    // A time that stands or steps back: the places compared as they are (object_motion.hpp's time_step).
    const MotionPast past = MotionOwnPast(rows, motion_unit.x, motion_draw.x, max(motion_times.y - motion_times.x, 0.f), PlacementScale(motion_unit.z));
    previous = past.rows;
    MotionSetKnown(past.record != 0u);
    motion_stands = motion_known && MotionStands(past.rows, rows);
  }
  return motion_known;
}

// The shared motion shaders' names for them.
#define MotionPreviousPlacement MotionPastPlacement
#define MotionPreviousDeformed MotionPastDeformed
#define MotionPreviousRigidPlacement MotionPastRigidPlacement
#define motion_times motion_draw_times

#endif  // SRC_GAMES_TWATTILA_MOTION_PAST_HLSLI_
