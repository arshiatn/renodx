/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Object motion (object_motion.hpp): the constants of the motion shaders (motion_*.vs, motion_wind.ps,
// motion_unit.ps, motion_capture.ps, motion_rigid.cs) and the placement table. A unit's placement is its instance's world rows (TEXCOORD0-2 of the
// game's skinned shaders; y up, metres) and its bone base (TEXCOORD3.x: its bones start there in the animation texture,
// three texels each); each frame the units' redraw records every placement in the table's cells within PLACEMENT_REACH
// of it, and its bones once per soldier in a pool found by bone key (motion_unit.ps); the next frame each unit takes last
// frame's placement of the same mesh nearest its own (MotionPreviousPlacement) and skins its vertices with last frame's
// bones there: nothing else names a soldier from one frame to the next.
#ifndef SRC_GAMES_TWATTILA_MOTION_HLSLI_
#define SRC_GAMES_TWATTILA_MOTION_HLSLI_

cbuffer motion_VS : register(b12)
{
  float4 motion_current[4];   // the camera's view-projection rows (Attila's c9-c12 without the jitter)
  float4 motion_previous[4];  // last frame's
  float4 motion_times;        // x last frame's time_in_sec, y this frame's, zw the render size
  uint4 motion_unit;          // x the draw's mesh key, y 1: last frame's placements recorded (motion_past.hlsli: the
                              // draw may have a past, for every kind), z 1: the campaign map
                              // (PlacementScale; last frame's bones unknown), w units: the draw's animation texture (part
                              // of the bone key), rigid objects and deformed meshes: the draw's slot
  uint4 motion_draw;          // deformed meshes: x the draw's first position, y its positions, z its first vertex;
                              // motion_past.hlsli's rigid objects: x the last of its place cells
  float4 motion_jitter;       // the rows' jitter in clip space (xy this frame's, zw last frame's; Shogun 2), else 0
  float4 motion_game_jitter;  // in-draw motion (motion_draw_*.vs): the jitter the game's rows hold (xy, clip per w)
#ifdef MOTION_PAST
  float4 motion_eye;  // xyz this frame's eye: both cameras' rows above take places from it (motion_past.hlsli MotionClip)
#endif
}

// FP16's largest finite: a larger motion is stored as it (the motion targets' halves, f32tof16, and the bridge's
// R16G16_FLOAT round to zero, a value past the range giving the largest finite one, not infinity: D3D11.3 functional
// spec 3.2.2), off the screen (no history) all the same.
static const float MOTION_LARGEST = 65504.f;

// The motion in render pixels from a surface's clip position now to where it was last frame (x right, y down, without
// the jitter). Behind or on last frame's camera plane (w <= 0 there): not seen last frame, motion 0 as NVIDIA's (RTXDI
// FullSample GBufferHelpers.hlsli, RTXPT ComputeMotionVector, Donut GetMotionVector: `if (prevClipPos.w <= 0) return 0`).
float2 MotionPixels(float4 clip, float4 previous_clip)
{
  if (previous_clip.w <= 0.f) return 0.f;
  const float2 now = clip.xy / clip.w - motion_jitter.xy;
  const float2 before = previous_clip.xy / previous_clip.w - motion_jitter.zw;
  const float2 motion = (before - now) * float2(0.5f, -0.5f) * motion_times.zw;
  return all(isfinite(motion)) ? motion : 0.f;
}

// The motion target's texel (object_motion.hpp, R32G32_UINT: half the bytes of four floats): the motion as two halves,
// the depth's bits (0: not written).
uint2 MotionTexel(float2 motion, float depth)
{
  return uint2(f32tof16(motion.x) | (f32tof16(motion.y) << 16), asuint(depth));
}

bool MotionTexelWritten(uint2 texel)
{
  return texel.y != 0u;
}

float2 MotionTexelMotion(uint2 texel)
{
  return float2(f16tof32(texel.x), f16tof32(texel.x >> 16));
}

float MotionTexelDepth(uint2 texel)
{
  return asfloat(texel.y);
}

// What a pixel's own motion is: none (nothing that moves on its own there), not known (it is there, without a past: its
// motion is the camera's), known. The stored depth's sign carries it, negative: not known [OURS: NVIDIA's samples always
// have an object's last transform; here a miss is told from a hit]. A bool test of it is "there is one".
static const uint MOTION_NONE = 0u;
static const uint MOTION_NOT_KNOWN = 1u;
static const uint MOTION_KNOWN = 2u;

uint MotionWord(float motion_depth)
{
  return (motion_depth < 0.f) ? MOTION_NOT_KNOWN : MOTION_KNOWN;
}

// The word into a motion shader's clip position (its z negative: not known) and a redraw's stored depth: motion_past.hlsli
// (a host with Shaders::past_compute_shader) defines them, the others store the depth as it is.
#ifndef MOTION_PAST
#define MOTION_WORD(clip)
#define MOTION_STORED_DEPTH(clip, depth) (depth)
#endif

// Whether a motion target texel is of the final surface: its depth (without the word's sign) is the final depth [OURS:
// NVIDIA writes the motion in the geometry pass itself (RTXDI FullSample RasterizedGBuffer.hlsl:125 o_motion), so it is of
// the final surface by construction. The game's draws the add-on cannot patch are drawn again (object_motion.hpp's redraw),
// and the redraw's depth can differ from the game's in the last bits of the standard 24-bit depth: 3.999358e-6, about 67 of
// its steps (set 10-27, not measured since)].
bool MotionDepthMatches(float motion_depth, float depth)
{
  return abs(abs(motion_depth) - depth) <= 3.999358e-6f;
}

// What moves on its own at `pixel` (object_motion.hpp's targets; unbound: none) where its depth is the final `depth`: its
// motion in render pixels to where it was (x right, y down), from the game's own draw (`drawn_motion`; `drawn_depth` 0: not
// written) or from drawing it again (`redrawn`: MotionTexel). MOTION_NONE: the camera's is the pixel's.
uint ObjectMotionAt(Texture2D<uint2> redrawn, Texture2D<float2> drawn_motion, Texture2D<float> drawn_depth, int2 pixel,
                    float depth, out float2 motion)
{
  motion = 0.f;
  uint word = MOTION_NONE;
  const float written_depth = drawn_depth.Load(int3(pixel, 0));
  const uint2 texel = redrawn.Load(int3(pixel, 0));
  if (written_depth != 0.f && MotionDepthMatches(written_depth, depth)) {
    motion = drawn_motion.Load(int3(pixel, 0));
    word = MotionWord(written_depth);
  } else if (MotionTexelWritten(texel) && MotionDepthMatches(MotionTexelDepth(texel), depth)) {
    motion = MotionTexelMotion(texel);
    word = MotionWord(MotionTexelDepth(texel));
  }
  return word;
}

// The table's cells (a power of two) and placements per cell, as object_motion.hpp Shaders makes them; a unit moves less than
// PLACEMENT_REACH in a frame, and soldiers stand further apart. A game without soldiers in it says its own before the include.
#ifndef MOTION_PLACEMENT_CELLS
#define MOTION_PLACEMENT_CELLS 65536u
#endif
#ifndef MOTION_PLACEMENT_SLOTS
#define MOTION_PLACEMENT_SLOTS 8u
#endif
#ifndef MOTION_PLACEMENT_REACH  // soldiers stand further apart than this (OP-393)
#define MOTION_PLACEMENT_REACH 0.5f
#endif
static const uint PLACEMENT_CELLS = MOTION_PLACEMENT_CELLS;
static const uint PLACEMENT_SLOTS = MOTION_PLACEMENT_SLOTS;
static const float PLACEMENT_REACH = MOTION_PLACEMENT_REACH;
static const float PLACEMENT_CELL = 2.f * PLACEMENT_REACH;  // [NV: RTX Remix rtx_draw_call_tracker.cpp:264]

// The cells' and reach's scale: the campaign map's world is about a twentieth of the battle's (its camera's near plane 1,
// far 500; a city's pieces a tenth of a unit wide), else a city shares a cell's slots and its pieces take a neighbour's
// place (ATN's v120 trace: city walls jittering, ~95 pixels of motion with a still camera) [OURS: no game gives the scale].
float PlacementScale(uint campaign)
{
  return (campaign != 0u) ? 0.05f : 1.f;
}
// The bone pool: a soldier's first BONE_TEXELS texels (96 bones) from its bone base, BONE_SOLDIERS soldiers a frame,
// found by bone key in a table of BONE_SLOTS.
static const uint BONE_TEXELS = 288u;
static const uint BONE_SOLDIERS = 16384u;
static const uint BONE_SLOTS = 32768u;
static const uint BONE_PROBES = 16u;

// A point drawn only for its pixel shader's writes (records, captures): a pixel of its own on a 64 x 64 grid over the
// viewport, by `index` and the draw's mesh key (points on one pixel are shaded one after another: ~4 ms a frame with a
// unit of cavalry on screen, all on the viewport's corner).
float4 MotionScatterPoint(uint index)
{
  const uint cell = (index + motion_unit.x) & 4095u;
  const float2 grid = (float2(cell & 63u, cell >> 6) + 0.5f) / 64.f;
  return float4(grid * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.5f, 1.f);
}

// A cell's slots by mesh too: a lookup wants its own mesh alone, and soldiers packed in a melee would fill a shared
// cell's slots with each other's meshes (one left out has no previous placement: camera motion only).
uint PlacementCell(int2 cell, uint mesh_key)
{
  return ((asuint(cell.x) * 73856093u) ^ (asuint(cell.y) * 19349663u) ^ (mesh_key * 83492791u)) & (PLACEMENT_CELLS - 1u);
}

// A placement into this frame's table (`keys`: a key per slot, 0 empty; `placements`: four rows per slot) in every cell
// within PLACEMENT_REACH of `position` (x, z), under `key` (one per placement: its first writer in a cell takes a slot,
// later ones find it); true when this call took one. `scale`: PlacementScale.
bool MotionRecord(RWBuffer<uint> keys, RWBuffer<uint4> placements, uint key, float2 position, float4 rows[3], uint4 extra,
                  float scale)
{
  if (!all(isfinite(position)) || !isfinite(scale) || scale <= 0.f) return false;
  const float2 low = floor((position - PLACEMENT_REACH * scale) / (PLACEMENT_CELL * scale));
  const float2 high = floor((position + PLACEMENT_REACH * scale) / (PLACEMENT_CELL * scale));
  // Beyond consecutive float integers, ++float can stop progressing. Reject unusable cells before conversion.
  if (!all(isfinite(low)) || !all(isfinite(high))
      || any(abs(low) > 16777214.f) || any(abs(high) > 16777214.f)) return false;
  const int2 first_cell = int2(low);
  const int2 span = int2(high) - first_cell;
  // The one-cell-wide reach can cover at most three cells after floating-point rounding.
  if (any(span < 0) || any(span > 2)) return false;
  bool took = false;
  [loop]
  for (int z = 0; z <= span.y; ++z) {
    [loop]
    for (int x = 0; x <= span.x; ++x) {
      const uint first = PlacementCell(first_cell + int2(x, z), extra.x) * PLACEMENT_SLOTS;
      [loop]
      for (uint slot = first; slot < first + PLACEMENT_SLOTS; ++slot) {
        // A plain read first: every pixel of a unit records the same key, and atomics on the same slots from all of them
        // serialized (a screen full of soldiers cost ~30 ms at 4K). Only an empty slot takes the atomic.
        const uint seen = keys[slot];
        if (seen == key) break;
        if (seen != 0u) continue;
        uint previous_key;
        InterlockedCompareExchange(keys[slot], 0u, key, previous_key);
        if (previous_key == key) break;
        if (previous_key != 0u) continue;
        placements[slot * 4u] = asuint(rows[0]);
        placements[slot * 4u + 1u] = asuint(rows[1]);
        placements[slot * 4u + 2u] = asuint(rows[2]);
        placements[slot * 4u + 3u] = extra;
        took = true;
        break;
      }
    }
  }
  return took;
}

// A soldier's bones this frame: its bone base in its draw's animation texture (`animation_key`: object_motion.hpp's).
uint BoneKey(float raw_base, uint animation_key)
{
  return ((asuint((int)floor(0.5f + raw_base)) * 2654435761u) ^ (animation_key * 40503u)) | 1u;
}

uint BoneSlot(uint key, uint probe)
{
  return (key + probe * 7919u) % BONE_SLOTS;
}

// Last frame's table: per slot a key (0: empty) and four rows as uints: the world rows, then (the mesh key, the bone key,
// the bone base as the instance had it, the animation texture's width); its bone keys (BONE_SLOTS, then the pool's
// count) and their pool entries + 1 (0: none), and the pool (BONE_TEXELS per entry).
Buffer<uint> motion_previous_bone_keys : register(t11);
Buffer<uint> motion_previous_bone_entries : register(t12);
Buffer<float4> motion_previous_bones : register(t13);
Buffer<uint> motion_previous_keys : register(t14);
Buffer<uint4> motion_previous_placements : register(t15);

// Last frame's placement of this draw's mesh nearest `rows`' (within PLACEMENT_REACH), and its bone record; false: none.
bool MotionPreviousPlacement(float4 rows[3], out float4 previous[3], out uint4 previous_bones)
{
  previous = rows;
  previous_bones = 0u;
  if (motion_unit.y == 0u) return false;
  const float2 position = float2(rows[0].w, rows[2].w);
  const float scale = PlacementScale(motion_unit.z);
  const uint first = PlacementCell(int2(floor(position / (PLACEMENT_CELL * scale))), motion_unit.x) * PLACEMENT_SLOTS;
  float nearest = PLACEMENT_REACH * PLACEMENT_REACH * scale * scale;
  bool found = false;
  [loop]
  for (uint slot = first; slot < first + PLACEMENT_SLOTS; ++slot) {
    if (motion_previous_keys[slot] == 0u) break;
    const uint4 extra = motion_previous_placements[slot * 4u + 3u];
    if (extra.x != motion_unit.x) continue;
    const float4 row0 = asfloat(motion_previous_placements[slot * 4u]);
    const float4 row1 = asfloat(motion_previous_placements[slot * 4u + 1u]);
    const float4 row2 = asfloat(motion_previous_placements[slot * 4u + 2u]);
    const float3 offset = float3(row0.w, row1.w, row2.w) - float3(rows[0].w, rows[1].w, rows[2].w);
    const float distance_squared = dot(offset, offset);
    if (distance_squared < nearest) {
      nearest = distance_squared;
      previous[0] = row0;
      previous[1] = row1;
      previous[2] = row2;
      previous_bones = extra;
      found = true;
    }
  }
  // The campaign's animals: their poses at the frame's end are not what they drew with (rainbow motion, jittering under DLAA,
  // ATN's debug37): this frame's pose at last frame's place [OURS: until their bones are recorded at the draw, R-2322c N3].
  if (motion_unit.z != 0u) previous_bones = 0u;
  return found;
}

// A rigid object (rigidcommon's instance rows, POSITION1-3) moves on its own (motion_rigid.cs): its records are
// (rows, (mesh key, velocity per frame)) and stand where it will be next frame (position + velocity), so fast ones
// (projectiles) are found again too.
// MOTION_OWN_CLOCK (a game whose effects move by their instance's own clock, not by time_in_sec): the record keeps that
// clock too, so an effect's last vertex has last frame's rows and clock [NV: Donut gbuffer_vs.hlsl:101 prevPos, the whole
// vertex of last frame]; the velocity then is three halves (yz), the clock w. Without the define: no clock, 0.
float3 MotionRigidVelocity(uint4 extra)
{
#ifdef MOTION_OWN_CLOCK
  return float3(f16tof32(extra.y), f16tof32(extra.y >> 16), f16tof32(extra.z));
#else
  return asfloat(extra.yzw);
#endif
}

float MotionRigidClock(uint4 extra)
{
#ifdef MOTION_OWN_CLOCK
  return asfloat(extra.w);
#else
  return 0.f;
#endif
}

// MOTION_OWN_TURN (a game whose equal things stand at one place, each turned its own way: a banner's sides): how far apart two
// placements are by turn, size and the way from the place itself. Of those that match equally well the nearest one is taken, the same one first
// [NV: RTX Remix rtx_draw_call_tracker.cpp findOrCreateReplacementInstance: the exact transform first]. Without the define: 0.
float MotionTurnApart(float4 rows[3], float4 row0, float4 row1, float4 row2)
{
#ifdef MOTION_OWN_TURN
  const float4 x = rows[0] - row0;
  const float4 y = rows[1] - row1;
  const float4 z = rows[2] - row2;
  return dot(x, x) + dot(y, y) + dot(z, z);
#else
  return 0.f;
#endif
}

// Whether a candidate is nearer than the nearest one so far, by their squared distances from the prediction. MOTION_OWN_TURN: distances
// within 1 % are equal, and then clock, turn and the way from the place itself decide. One that came beside an equal one took that
// one's place in its first frame; from then on both records are equally far by their predictions, and the rounding of the recorded
// velocity's halves would decide [OURS OP-393: the 1 %. RTX Remix predicts nothing, it measures the way from the place itself alone:
// rtx_draw_call_tracker.cpp:320]. Known limit: one that follows less than two frames' way behind an equal one keeps that one's place as
// long as both fly steadily (the other's old place is the nearer one).
#ifdef MOTION_OWN_TURN
bool MotionNearer(float distance_squared, float nearest, float pose_apart, float nearest_pose)
{
  return distance_squared < nearest * 0.99f || (distance_squared <= nearest * 1.01f && pose_apart < nearest_pose);
}
#else  // words in place of a function: fxc gives three of Warhammer II's shaders other bytes around a call
#define MotionNearer(distance_squared, nearest, pose_apart, nearest_pose) \
  ((distance_squared) < (nearest) || ((distance_squared) == (nearest) && (pose_apart) < (nearest_pose)))
#endif

// Last frame's placement of this draw's mesh nearest `rows`' by that prediction. `clock`: the instance's own now, last
// frame's on return (none found: now's); of effects at one place (a spell's waves, one started after another) the one with
// the nearest clock [NV: RTX Remix rtx_draw_call_tracker.cpp:274: of those that match equally well, the nearest pose].
bool MotionPreviousRigidPlacement(float4 rows[3], out float4 previous[3], inout float clock)
{
  previous = rows;
  if (motion_unit.y == 0u) return false;
  const float3 position = float3(rows[0].w, rows[1].w, rows[2].w);
  const float scale = PlacementScale(motion_unit.z);
  const uint first = PlacementCell(int2(floor(position.xz / (PLACEMENT_CELL * scale))), motion_unit.x) * PLACEMENT_SLOTS;
  float nearest = PLACEMENT_REACH * PLACEMENT_REACH * scale * scale;
  float nearest_pose = 0.f;
  float previous_clock = clock;
  bool found = false;
  [loop]
  for (uint slot = first; slot < first + PLACEMENT_SLOTS; ++slot) {
    if (motion_previous_keys[slot] == 0u) break;
    const uint4 extra = motion_previous_placements[slot * 4u + 3u];
    if (extra.x != motion_unit.x) continue;
    const float4 row0 = asfloat(motion_previous_placements[slot * 4u]);
    const float4 row1 = asfloat(motion_previous_placements[slot * 4u + 1u]);
    const float4 row2 = asfloat(motion_previous_placements[slot * 4u + 2u]);
    const float3 offset = float3(row0.w, row1.w, row2.w) + MotionRigidVelocity(extra) - position;
    const float distance_squared = dot(offset, offset);
    const float pose_apart = abs(MotionRigidClock(extra) - clock) + MotionTurnApart(rows, row0, row1, row2);
    if (MotionNearer(distance_squared, nearest, pose_apart, nearest_pose)) {
      nearest = distance_squared;
      nearest_pose = pose_apart;
      previous[0] = row0;
      previous[1] = row1;
      previous[2] = row2;
      previous_clock = MotionRigidClock(extra);
      found = true;
    }
  }
  clock = previous_clock;
  return found;
}

bool MotionPreviousRigidPlacement(float4 rows[3], out float4 previous[3])
{
  float clock = 0.f;
  return MotionPreviousRigidPlacement(rows, previous, clock);
}

// A deformed mesh (cloth, sails, ropes: vertices the CPU moves each frame) is captured each frame (motion_capture_*.vs,
// motion_capture.ps): its world positions by vertex from its first position, and its anchor (its first index's vertex)
// by draw slot and in the table, as (mesh key, first position, positions, anchor vertex) at the anchor. Last frame's
// positions, this frame's anchors.
Buffer<float4> motion_previous_positions : register(t9);
Buffer<float4> motion_anchors : register(t10);

// Last frame's world position of this draw's `vertex` (the same mesh's anchor nearest this frame's); false: none.
bool MotionPreviousDeformed(uint vertex, out float4 previous_world)
{
  previous_world = 0.f;
  const float4 anchor = motion_anchors[motion_unit.w];
  float4 rows[3] = {float4(1.f, 0.f, 0.f, anchor.x), float4(0.f, 1.f, 0.f, anchor.y), float4(0.f, 0.f, 1.f, anchor.z)};
  float4 previous_rows[3];
  uint4 previous;
  if (!MotionPreviousPlacement(rows, previous_rows, previous) || vertex >= previous.z) return false;
  previous_world = motion_previous_positions[previous.y + vertex];
  return true;
}

// Last frame's pool entry + 1 for a bone key (0: none, or the pool was full).
uint MotionPreviousBoneEntry(uint key)
{
  [loop]
  for (uint probe = 0u; probe < BONE_PROBES; ++probe) {
    const uint slot = BoneSlot(key, probe);
    const uint found = motion_previous_bone_keys[slot];
    if (found == key) return motion_previous_bone_entries[slot];
    if (found == 0u) return 0u;
  }
  return 0u;
}

// A Debug View's colour for a motion in pixels: the direction as the hue, brighter the faster (32 pixels a frame: full).
float3 MotionColour(float2 motion)
{
  const float hue = atan2(motion.y, motion.x) * (0.5f / 3.14159265f) + 0.5f;
  const float3 rgb = saturate(abs(frac(hue + float3(0.f, 2.f / 3.f, 1.f / 3.f)) * 6.f - 3.f) - 1.f);
  return rgb * saturate(log2(1.f + length(motion)) / 5.f);
}

#endif  // SRC_GAMES_TWATTILA_MOTION_HLSLI_
