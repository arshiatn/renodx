/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray tracing's placed meshes (dlaa_helper/rt_d3d12.hpp, bridge v14): the TLAS instance descs after the
// CPU's, in four passes (`mode`) over one list of items: this request's draws' instances (drawn), then, with
// PLACE_WITH_KEPT, the last dispatch's placed descs (kept: their mesh's BLAS as it is now, but those drawn more than
// `recent_frames` ago, of released meshes, of meshes drawn moving now, or undrawn inside the view: KEPT_IN_VIEW_FRAMES,
// at once where the frame drew none of their mesh or placed all of it). Clear (the dedupe table and its owners, the descs
// past the CPU's, the counters), claim (each item's key in the table, the lowest item its owner), count (the owners, by
// groups of 64, and their places: the groups' and blocks' prefix sums by the last group of each block and the last block)
// and write (each owner's desc at its place). Two runs of one request place the same descs in the same order, whatever
// order the GPU ran the threads in (the first-come dedupe and appends kept a different duplicate and order each time).
// A mesh's instance at one place (1 cm) once,
// the drawn first: instances stay while their mesh is drawn elsewhere (off-screen casters). Each desc keeps the frame
// it was drawn in (InstanceContributionToHitGroupIndex: no hit groups here; with RT_HIT_MATERIALS what is left of a fading one too:
// rt_fade_word.hlsli). Degenerate rows: left out. A hidden draw's
// instances (swaying leaves, their compact copy traced instead) go in with mask 0 (no ray meets them; grass's: only the
// short ambient rays, GRASS_STILL_INSTANCE), kept ones shown.
// Grass outside the view or past Grass Ray Tracing Range (drawn or kept) stays out: GrassInScene. A hidden draw's instance
// SwayTraced turns down (its swaying copy left out: rt_sway.hlsli) is shown; none of a
// draw with PLACE_SWAYS_WHOLE is. A draw whose swaying copy found no room does not come here hidden (rt_d3d12.hpp swaying_rows).
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_place.h -Vn RT_PLACE.
#include "./rt_kept_view.hlsli"
#include "./rt_sway.hlsli"
#include "./rt_fade_word.hlsli"
#if defined(BODIES)
// Which of last frame's placed things each one is (rt_body_map.h).
#include "./rt_body_map.hlsli"
#endif

#if defined(RT_HIT_MATERIALS)
// Beside each desc its instance's entry and surface (rt_hit_materials.hlsli), at the same index of the half this dispatch writes: a drawn
// one's from the frame's, a kept one's whole from the last dispatch's half. Read through the same views: a buffer cannot be both.
#define HIT_MATERIALS_WRITTEN
#include "./rt_hit_materials.hlsli"
#include "./rt_hit_textures.hlsli"
SamplerState pattern_sampler : register(s0);  // rt_scene.hlsli alpha_sampler: linear, wrapping
RWStructuredBuffer<HitEntry> entries_written : register(u0, space5);
RWStructuredBuffer<HitSurface> own_surfaces_written : register(u4, space5);
StructuredBuffer<HitSurface> hit_surfaces : register(t2, space5);            // the frame's, by the jobs' numbers
StructuredBuffer<uint4> hit_instance_values : register(t14, space5);         // four an instance
static const uint HALF_WRITTEN = 0x80000000u;  // in `mode`: the second half
static const uint NO_INSTANCE_VALUES = 0xFFFFFu;  // dlaa_bridge.h RT_NO_VALUES
// DrawnInstance's: its job's surface and first instance's values, its place among the job's instances, its own rows.
static uint drawn_surface;
static uint drawn_values;
static uint drawn_place;
static float4 drawn_rows[3];
#endif

ByteAddressBuffer instances_before : register(t0);  // the last dispatch's descs (the kept ones' source)
ByteAddressBuffer rows_streamed : register(t7);  // the placed draws' rows, 16 bytes a texel: an instance's rows 0-2 in four of them
// The records' BLAS addresses (two uints each: 0 not a placed mesh now, bit 0 drawn moving now, bit 1 grass, bit 2 drawn
// this frame, bit 3 all its instances placed this frame, bit 4 ever drawn moving, bit 5 a solid cut-out, bit 6 drawn in one
// frame alone so far, bit 7 drawn, its turn rested this frame), then the jobs (two uint4 each: first drawn instance, instances,
// rows texel, flags; record, with BODIES its first instance's record of the add-on's (BODY_NONE: none), BODY_RIGID_NEW where its mesh
// was built in this request, and which of body_map's lists by record is this frame's;
// with RT_HIT_MATERIALS its surface in hit_surfaces (0: none) and its first instance's values, 0).
ByteAddressBuffer table : register(t8);
RWByteAddressBuffer instances_written : register(u6);  // D3D12_RAYTRACING_INSTANCE_DESC, 64 bytes each
RWStructuredBuffer<float4> build_rows : register(u7);  // three per record
// Two per record: the smallest corner of the mesh in its own space, w 1 (0: no box known), and the largest (rt_kept_boxes).
StructuredBuffer<float4> kept_boxes : register(t18);
// The counters (written, the last dispatch's written and CPU instances, this one's CPU instances), then the dedupe
// table (a key each, 0 empty).
RWByteAddressBuffer state : register(u8);
// The dedupe's scratch (rt_d3d12.hpp PlacedRoom::tlas_scratch, written anew each request: its parts below SCRATCH_OWNERS).
// Coherent: the count pass's last groups read the other groups' counts.
globallycoherent RWByteAddressBuffer scratch : register(u0, space1);

cbuffer Dispatch : register(b1) {
  uint mode;            // MODE_*, PLACE_WITH_KEPT
  uint job_count;
  uint instance_count;  // this request's drawn instances (the first items)
  uint first_instance;  // the CPU's instances (the placed descs follow them)
  uint frame;
  uint max_instances;
  uint recent_frames;
  uint record_count;  // the table's records (the jobs after them)
};

cbuffer Camera : register(b2) {
  float4 view_projection[4];  // the trace's camera registers: clip = (dot(position, [0]), ...); all 0: none
  uint sway_flags;            // rt_sway.hlsli
  float sway_range;
  uint table_entries;  // a power of two: rt_d3d12.hpp placed_capacity_ x 2
  float grass_range;   // Grass Ray Tracing Range (metres along the view; 0: any): rt_sway.hlsli InViewRange
};

static const uint MODE_CLEAR = 0u;
static const uint MODE_CLAIM = 1u;
static const uint MODE_COUNT = 2u;
static const uint MODE_WRITE = 3u;
static const uint MODE_FILL = 4u;  // WARP only (rt_d3d12.hpp warp_): after the write
static const uint MODE_MASK = 15u;
static const uint PLACE_WITH_KEPT = 16u;  // in `mode`: the kept items follow the drawn ones
static const uint PLACE_FOLIAGE = 1u;  // alpha-tested: not forced opaque
static const uint PLACE_HIDDEN = 2u;   // mask 0 while drawn
static const uint PLACE_GRASS = 4u;    // GRASS_INSTANCE (most rays pass it), kept GRASS_KEPT_FRAMES off-screen
static const uint PLACE_CUT_OUT = 8u;  // with PLACE_FOLIAGE: CUT_OUT_INSTANCE (a fence, a thatched wall: no light through it)
static const uint PLACE_THIN = 16u;    // cloth: SOLID_INSTANCE, but the rays ask about it (rt_d3d12.hpp GeometryFlags)
static const uint PLACE_CARD = 32u;    // with PLACE_FOLIAGE: a far tree's three cards (CARD_INSTANCE, their micromaps decide)
static const uint PLACE_TABLE_CLOTH = 1024u;  // with PLACE_THIN: cloth in one place by a picture (rt_scene.hlsli TableCloth), TABLE_CLOTH_INSTANCE too
static const uint PLACE_LISTED = 64u;  // dlaa_bridge.h RT_PLACE_LISTED: each once in its list, asked for no other at its place
static const uint PLACE_OMMS_OFF = 128u;  // its BLAS was built so that an instance may leave its micromaps out (rt_d3d12.hpp Mesh::omms_off)
static const uint PLACE_SWAYS_WHOLE = 256u;  // with PLACE_HIDDEN: no swaying copy of it is left out (Swaying Trees at Any Distance)
// In `sway_flags` beside rt_sway.hlsli's (dlaa_bridge.h RT_ONE_AT_A_PLACE): a kept instance goes where the frame placed another mesh.
static const uint PLACE_ONE_AT_A_PLACE = 4u;
// And dlaa_bridge.h RT_SCENE_OWN_MOTION: a kept instance judged by its own mesh's motion and its box.
static const uint PLACE_OWN_MOTION = 8u;
// And dlaa_bridge.h RT_SCENE_CARDS: far trees stand as cards. The game fades a tree from its mesh to its card over a distance and draws both
// there, their shares adding up to 1 (the 4th texel's w of a drawn instance's rows: 1 - its share, so 0 is whole). One of them stands in the
// rays, whole: the one with the greater share [NV: one state a plant, a hard change: forest_2_update_groups.comp.hlsl:60-134]
// [OURS OP-448: the game picks the level and fades, so the shares are the game's]. Kept instances have no share: a kept mesh was placed
// lately and still counts (a still mesh is placed every 4th frame), a kept card goes where a mesh stands.
static const uint PLACE_CARDS = 64u;
static const uint INSTANCE_CULL_DISABLE = 1u;  // D3D12_RAYTRACING_INSTANCE_FLAG_*
static const uint INSTANCE_FORCE_OPAQUE = 4u;
static const uint INSTANCE_FORCE_NON_OPAQUE = 8u;  // cloth's: its geometry is not opaque anyway, a kept instance is known by it
static const uint INSTANCE_DISABLE_OMMS = 32u;
static const uint INSTANCE_SOLIDS = INSTANCE_FORCE_OPAQUE | INSTANCE_FORCE_NON_OPAQUE;  // either: SOLID_INSTANCE's (and a card's)
// Instance masks (rt_d3d12.hpp): a solid mesh's, a leaves' mesh's (alpha-tested),
// grass's.
static const uint SOLID_INSTANCE = 0x01u;
static const uint TABLE_CLOTH_INSTANCE = 0x02u;  // beside a solid's
static const uint LEAF_INSTANCE = 0x04u;
static const uint GRASS_INSTANCE = 0x08u;
static const uint CUT_OUT_INSTANCE = 0x40u;
static const uint CARD_INSTANCE = 0x80u;
// The top bit of a record's BLAS address (rt_d3d12.hpp record_blas_): a far tree's cards.
static const uint CARD_ADDRESS = 0x80000000u;
static const uint GRASS_STILL_INSTANCE = 0x20u;
// Grass kept two turns (the addon places a still mesh every 4th frame): its shadows are short, and fields of it kept 5 s
// multiplied the instances every ray met (ATN's 2026-10-29 profile: 46-65 K placed).
static const uint GRASS_KEPT_FRAMES = 8u;
// A kept instance undrawn this many frames (two turns) with its origin (with PLACE_OWN_MOTION its box) inside the view is
// gone (the game drew another level of detail there, or nothing): kept recent_frames, a coarser copy darkened the finer one
// for seconds (ATN 2026-10-29: surfaces black a few seconds while zooming); at once where the frame drew none of its mesh or placed all of
// it (the addon places a still mesh every 4th frame, and the frame after its instances changed; until then not placed
// again need not mean gone). Off-screen casters stay.
static const uint KEPT_IN_VIEW_FRAMES = 8u;
// A mesh ever drawn moving, however long `recent_frames` keeps the rest: kept long, one walking off leaves a trail. With
// PLACE_OWN_MOTION also one drawn in one frame alone: garbage of a frame would stay for the battle.
static const uint MOVED_KEPT_FRAMES = 300u;
static const uint STATE_WRITTEN = 0u;
static const uint STATE_BEFORE = 4u;
static const uint STATE_CPU_BEFORE = 8u;
static const uint STATE_CPU = 12u;
static const uint STATE_TABLE = 16u;
static const uint FRAME_MASK = 0xFFFFFFu;
static const uint DRAWN_FRAMES = FADE_MARK - 1u;  // the frame in a desc's word: under the mark in every build, for every ray reads that
static const float MAX_TRANSLATION = 2.0e5f;  // metres from the BLAS's place (battle maps: a few kilometres)
static const float MAX_SCALE = 1000.f;
// How far outside the view's sides a grass patch still goes in (metres): the patch's size and its shadow at a low sun.
static const float GRASS_VIEW_MARGIN = 16.f;
// Behind the scratch's parts (rt_d3d12.hpp MakePlacedRoom): the cards this dispatch placed and the largest one's radius (half its box's
// diagonal by its size; a positive float's bits order as the float does). The host copies both to the head of the trees' rows (t24 of
// space 5). Not in `state`: a recording holds that buffer at its size.
uint ScratchCards() {
  return table_entries * 13u + 32u;
}
// The scratch's parts (bytes from 0: a table entry's owner, an item's slot, a table entry's check, then the groups' and
// blocks' uint4s and the blocks counted; rt_place_scratch.hpp's room for them): the table's slots' owners (~item, the
// lowest item's: InterlockedMax; 0 none), each item's slot + 1 (0: not placed; ITEM_UNSLOTTED: placed past a full run of the
// table, as before without a dedupe), the second half of each slot's key (Insert), each group's of 64 items (its owners' bits,
// their count, its place in its block), each block's of 64 groups (its groups counted, its owners, its place), then the
// blocks counted.
static const uint SCRATCH_OWNERS = 0u;
static const uint ITEM_UNSLOTTED = 0xFFFFFFFFu;
static const uint TABLE_FULL = 0xFFFFFFFFu;

uint ScratchItems() {
  return table_entries * 4u;
}

uint ScratchChecks() {
  return table_entries * 8u;
}

uint ScratchGroups() {
  return table_entries * 12u;
}

uint ScratchBlocks() {
  return ScratchGroups() + table_entries / 4u;
}

// The items: the drawn instances, then (PLACE_WITH_KEPT) the last dispatch's descs from its CPU ones on; at most one a
// table entry (the scratch's room).
uint ItemCount() {
  return min(instance_count + (((mode & PLACE_WITH_KEPT) != 0u) ? max_instances : 0u), table_entries);
}

// False: a grass patch at `position` (its origin in the world) is outside the view's four sides moved out by
// GRASS_VIEW_MARGIN, or past `grass_range`. Its shadows are short, and Grass Always Drawn draws every cell, also behind
// the camera (ATN's debug28: trees' and grass's shadows flickering and gone with it).
bool GrassInScene(float3 position) {
  return InViewRange(position, view_projection[3], grass_range)
         && (!any(view_projection[3] != 0.f)
             || NearView(float4(position, 1.f), view_projection[0], view_projection[1], view_projection[3], GRASS_VIEW_MARGIN));
}

// `recent_frames` past the old rules' longest: kept until the scene ends (Host::keep_placed). A solid mesh's instance placed
// lately, not placed again, with one of its mesh placed now within a cell or two: moved (a rigid draw says nothing of it;
// off-screen, one more copy at each placement would stay for good). Leaves stay: a tree beside one the cascades dropped.
static const uint KEPT_LONG_FRAMES = 3600u;
static const float MOVED_CELL_METRES = 1.f;

// Whether that guess by a solid piece's neighbours is asked: not where the add-on says which meshes move (a row of stakes left
// the scene one by one as the camera panned past it).
bool MovedByNeighbours() {
  return recent_frames > KEPT_LONG_FRAMES && (sway_flags & PLACE_OWN_MOTION) == 0u;
}

// A desc's key: its record and its place in centimetres; grass's across only, in 10 cm cells (its blades' shrink with the
// camera's distance lifts it: a moving camera made a new key at each placement, its kept copy stayed beside the new one,
// twice the grass in the shadows and in every ray's TLAS until it stopped, ATN's debug33).
// 64 bits, as the keys NVIDIA's hash grid stores and compares [NV: SHaRC HashGridCommon.h:179-197, :268-285]; there the cell
// itself, here two hashes of 32 of it (record and place take 92 bits). With one hash, 5 of 150,000 things at places by chance shared
// another's key and were left out of the rays, and things of one mesh at one height more often: the first hash gives up to half of such
// cells a twin a few hundred cells away, the two together none.
uint2 CellKey(uint record, int3 cell) {
  uint key = record * 0x9E3779B1u;
  key = (key ^ asuint(cell.x)) * 0x85EBCA77u;
  key = (key ^ asuint(cell.y)) * 0xC2B2AE3Du;
  key = (key ^ asuint(cell.z)) * 0x27D4EB2Fu;
  uint check = (record ^ 0x165667B1u) * 0x27D4EB2Fu;
  check = (check ^ (check >> 15) ^ asuint(cell.x)) * 0x9E3779B1u;
  check = (check ^ (check >> 15) ^ asuint(cell.y)) * 0x85EBCA77u;
  check = (check ^ (check >> 15) ^ asuint(cell.z)) * 0xC2B2AE3Du;
  return uint2(key ^ (key >> 15), check ^ (check >> 15)) | 1u;
}

uint2 PlaceKey(uint record, float3 position, bool grass) {
  return CellKey(record, grass ? int3(floor(float3(position.x, 0.f, position.z) * 10.f)) : int3(floor(position * 100.f)));
}

// Past the records' 24 bits: never a PlaceKey's record.
uint2 MovedKey(uint record, int2 cell) {
  return CellKey(record | 0x80000000u, int3(cell.x, 0, cell.y));
}

// Where anything but grass was placed this frame, in 5 cm cells: never a PlaceKey's or a MovedKey's record.
uint2 ThingKey(int3 cell) {
  return CellKey(0xC0000000u, cell);
}

// Beside it with PLACE_CARDS: what stands at a tree's foot.
static const uint TREE_MESH = 1u;         // anything but grass and cards, with more than half of its share
static const uint TREE_CARD = 2u;         // a card with half of its share or more
static const uint TREE_FADING_CARD = 3u;  // one with less
uint2 TreeKey(uint kind, int3 cell) {
  return CellKey(0xC0000000u + kind, cell);
}

bool InTable(uint2 key) {
  uint slot = key.x & (table_entries - 1u);
  [loop]
  for (uint probe = 0u; probe < 32u; ++probe) {
    const uint found = state.Load(STATE_TABLE + slot * 4u);
    if (found == key.x && scratch.Load(ScratchChecks() + slot * 4u) == key.y) return true;
    if (found == 0u) return false;
    slot = (slot + 1u) & (table_entries - 1u);
  }
  return false;
}

// Whether one of `kind` stands within 2.5 cm of `place`.
bool TreeNear(uint kind, float3 place) {
  const int3 cell = int3(floor(place * 20.f - 0.5f));
  bool found = false;
  [loop]
  for (uint corner = 0u; corner < 8u && !found; ++corner) {
    found = InTable(TreeKey(kind, cell + int3(corner & 1u, (corner >> 1) & 1u, corner >> 2)));
  }
  return found;
}

// The key's slot in the table, put in where it was not (TABLE_FULL: a full run of the table). Its halves one after the other:
// each is written once a frame, so whoever writes a slot's second half owns the slot, and another key with the same first half
// goes on to the next.
uint Insert(uint2 key) {
  uint slot = key.x & (table_entries - 1u);
  [loop]
  for (uint probe = 0u; probe < 32u; ++probe) {
    uint previous = 0u;
    state.InterlockedCompareExchange(STATE_TABLE + slot * 4u, 0u, key.x, previous);
    if (previous == 0u || previous == key.x) {
      scratch.InterlockedCompareExchange(ScratchChecks() + slot * 4u, 0u, key.y, previous);
      if (previous == 0u || previous == key.y) return slot;
    }
    slot = (slot + 1u) & (table_entries - 1u);
  }
  return TABLE_FULL;
}

// `item` placed at `key`: the lowest item placed at a key owns it (its slot + 1 for SCRATCH_ITEMS).
uint Claim(uint2 key, uint item) {
  const uint slot = Insert(key);
  if (slot == TABLE_FULL) return ITEM_UNSLOTTED;
  scratch.InterlockedMax(SCRATCH_OWNERS + slot * 4u, ~item);
  return slot + 1u;
}

// A record's BLAS address and its bits; `card`: a far tree's cards.
uint2 RecordBlas(uint record, out bool card) {
  uint2 blas = table.Load2(record * 8u);
  card = (blas.y & CARD_ADDRESS) != 0u;
  blas.y &= ~CARD_ADDRESS;
  return blas;
}

// The job a drawn instance (`drawn_index` of this request's) belongs to; the jobs start at `jobs`.
uint DrawnJob(uint jobs, uint drawn_index) {
  uint low = 0u;
  uint high = job_count - 1u;
  while (low < high) {
    const uint middle = (low + high + 1u) / 2u;
    if (table.Load(jobs + middle * 32u) <= drawn_index) {
      low = middle;
    } else {
      high = middle - 1u;
    }
  }
  return low;
}

// How many frames ago the thing of a desc's word (its low 24 bits) was drawn.
uint UnseenFrames(uint drawn) {
  return (frame - drawn) & (((drawn & FADE_MARK) != 0u) ? FADE_FRAMES : DRAWN_FRAMES);
}

#if defined(RT_HIT_MATERIALS)
// The share of its pixels that the game keeps of a thing at `fade`: it reads the pattern `map` once a pixel, over 64 of them (0x066ED02C: the
// place on the screen in pixels / 64), so these 64 x 64 points are all that it can meet, in a map of any size.
// The count is NVIDIA's [NV: NVIDIA Texture Tools FloatImage.cpp alphaTestCoverage: the share of an image's points that pass the alpha test].
// [OURS OP-470: it stands in for the draw's alpha in RTX Remix's test, which the game's pattern does not follow: a wall is whole down to .75 and gone at .5.]
float KeptShare(uint kind, uint map, float fade, float burn) {
  static const uint PATTERN_SIDE = 64u;
  uint descriptor;
  float2 size;
  uint mips;
  float own_level;
  if (map == 0u || map == MATERIAL_TEXTURE_NUMBER || !HeldHitTexture(map, descriptor, size, mips, own_level)) return 1.f;  // not there yet: whole until it is gone
  const Texture2D<float4> pattern = hit_texture_views[NonUniformResourceIndex(descriptor)];
  uint kept = 0u;
  [loop]
  for (uint at = 0u; at < PATTERN_SIDE * PATTERN_SIDE; ++at) {
    const float value = pattern.SampleLevel(pattern_sampler, (float2(at % PATTERN_SIDE, at / PATTERN_SIDE) + 0.5f) / float(PATTERN_SIDE),
                                            max(own_level - log2(float(PATTERN_SIDE)), 0.f)).x;
    // The writers' own tests, of a point whose texture is opaque (rt_material.hlsli MaterialDecodeObject, _Tree, _Billboard).
    if (kind == MATERIAL_KIND_RIGID) {
      kept += (fade - value * (1.f - fade) >= 0.5f) ? 1u : 0u;
    } else if (kind == MATERIAL_KIND_LEAF) {
      kept += (value >= 0.05f + burn * burn && fade * saturate(value + fade) <= 0.5f) ? 1u : 0u;
    } else {
      kept += (value >= fade) ? 1u : 0u;
    }
  }
  return float(kept) / float(PATTERN_SIDE * PATTERN_SIDE);
}

// DrawnInstance's desc while the game fades the thing out: every ray asks about it then, and its word says how much is left. Rocks, the ground,
// units, branches and plants have no fade in the game's shaders; what sways is not placed (S4b); a campaign tree's goes with the
// camera's distance, which is no state of the tree.
void FadeDrawn(uint job_flags, inout uint4 tail) {
  const uint mask = tail.x >> 24;
  if (mask == 0u || (job_flags & PLACE_GRASS) != 0u || drawn_surface == 0u || drawn_values == NO_INSTANCE_VALUES) return;
  const HitSurface surface = hit_surfaces[drawn_surface];
  const HitMaterialRecord material = hit_materials[surface.material];
  const uint kind = material.form & MATERIAL_KIND;
  if ((material.form & (MATERIAL_CUTS | MATERIAL_NO_CLIP)) != MATERIAL_CUTS) return;
  const float4 values = asfloat(hit_instance_values[(drawn_values + drawn_place) * 4u]);
  const uint map = material.textures[MATERIAL_MAP_DISSOLVE] & MATERIAL_TEXTURE_NUMBER;
  float share = 1.f;
  uint how = 0u;
  if (kind == MATERIAL_KIND_RIGID) {
    const bool unlit = (material.form & MATERIAL_UNLIT) != 0u;
    if ((surface.flags & HIT_DRAW_UNTEXTURED) != 0u && !unlit) return;  // cut by its corners' alpha
    const float fade = floor(values.w) * 0.001f;
    if ((surface.flags & HIT_DRAW_DISSOLVES) != 0u) {
      // By the pattern in place of its texture's alpha.
      how = FADE_BY_NUMBER;
      share = (fade >= 0.75f) ? 1.f : (fade >= 0.5f) ? KeptShare(kind, map, fade, 0.f) : 0.f;
    } else if (!unlit && (surface.flags & HIT_DRAW_UNLIT) == 0u) {
      // Its texture's alpha times the fade, against .5: without a mask it is whole or gone.
      how = FADE_ASKS_MASK;
      share = (fade >= 0.5f) ? (((job_flags & PLACE_FOLIAGE) != 0u) ? min(fade, 1.f) : 1.f) : 0.f;
    }
  } else if (kind == MATERIAL_KIND_LEAF && (values.y > 0.f || values.z != 0.f)) {
    how = FADE_BY_NUMBER | FADE_ASKS_MASK;
    share = KeptShare(kind, map, saturate(values.y), values.z);
  } else if (kind == MATERIAL_KIND_BILLBOARD && values.z > 0.f) {
    how = FADE_BY_NUMBER | FADE_ASKS_MASK;
    share = KeptShare(kind, map, values.z, 0.f);
  }
  const uint kept = uint(round(share * float(FADE_WHOLE)));
  if (kept == FADE_WHOLE) return;
  uint flags = tail.y >> 24;
  uint group = mask;
  if ((job_flags & PLACE_FOLIAGE) == 0u) {
    // A solid thing is opaque twice, by its mesh and by its instance: neither now, and in the cut-outs' group, for the rays that ask the solids alone first.
    flags = (flags & ~INSTANCE_FORCE_OPAQUE) | INSTANCE_FORCE_NON_OPAQUE;
    if ((job_flags & PLACE_THIN) == 0u) group = CUT_OUT_INSTANCE;
  } else if ((job_flags & PLACE_OMMS_OFF) != 0u) {
    // Its micromaps' opaque texels would not ask [NV: dxvk-remix a437ee8 rtx_opacity_micromap_manager.cpp:1479: a dissolving thing gets none].
    flags |= INSTANCE_DISABLE_OMMS;
  }
  tail.x = (tail.x & FRAME_MASK) | ((kept != 0u ? group : 0u) << 24);
  tail.y = (flags << 24) | FADE_MARK | how | (kept << FADE_SHARE_SHIFT) | (frame & FADE_FRAMES);
}
#endif

// A drawn instance (`drawn_index` of this request's): its desc, its key, its job's flags, its place and how much of it the game shows
// (1 without PLACE_CARDS: Warhammer III's faded rows have another number there); false: left out.
bool DrawnInstance(uint drawn_index, out uint4 row0, out uint4 row1, out uint4 row2, out uint4 tail, out uint2 key, out uint job_flags,
                   out float3 position, out float share) {
  row0 = 0u;
  row1 = 0u;
  row2 = 0u;
  tail = 0u;
  key = 0u;
  job_flags = 0u;
  position = 0.f;
  share = 1.f;
  const uint jobs = record_count * 8u;
  const uint low = DrawnJob(jobs, drawn_index);
  const uint4 job = table.Load4(jobs + low * 32u);
  const uint record = table.Load(jobs + low * 32u + 16u);
  const uint instance = drawn_index - job.x;
  bool card;
  const uint2 blas = RecordBlas(record, card);
  if (instance >= job.y || (blas.x | blas.y) == 0u) return false;
  const float4 build0 = build_rows[record * 3u];
  const float4 build1 = build_rows[record * 3u + 1u];
  const float4 build2 = build_rows[record * 3u + 2u];
  const uint rows = (job.z + instance * 4u) * 16u;
  const float4 now0 = asfloat(rows_streamed.Load4(rows));
  const float4 now1 = asfloat(rows_streamed.Load4(rows + 16u));
  const float4 now2 = asfloat(rows_streamed.Load4(rows + 32u));
#if defined(RT_HIT_MATERIALS)
  const uint2 job_material = table.Load2(jobs + low * 32u + 20u);
  drawn_surface = job_material.x;
  drawn_values = job_material.y;
  drawn_place = instance;
  drawn_rows[0] = now0;
  drawn_rows[1] = now1;
  drawn_rows[2] = now2;
#endif
  // The build's 3 x 3 inverted (its cofactors' columns over its determinant), then its translation.
  const float3 cofactor0 = cross(build1.xyz, build2.xyz);
  const float3 cofactor1 = cross(build2.xyz, build0.xyz);
  const float3 cofactor2 = cross(build0.xyz, build1.xyz);
  const float determinant = dot(build0.xyz, cofactor0);
  const float3x3 inverse = transpose(float3x3(cofactor0, cofactor1, cofactor2)) / determinant;
  const float3x3 rotation = mul(float3x3(now0.xyz, now1.xyz, now2.xyz), inverse);
  const float3 translation = float3(now0.w, now1.w, now2.w) - mul(rotation, float3(build0.w, build1.w, build2.w));
  job_flags = job.w;
  position = float3(now0.w, now1.w, now2.w);
  if ((sway_flags & PLACE_CARDS) != 0u) share = 1.f - asfloat(rows_streamed.Load(rows + 60u));
  // Garbage rows (an instance moved far off or scaled past any mesh's size) leave it out: one spread the scene's bounds
  // until every ray met every instance.
  const float scale = max(max(length(rotation[0]), length(rotation[1])), length(rotation[2]));
  if (!(abs(determinant) > 9.997891e-13f) || !all(isfinite(rotation[0])) || !all(isfinite(rotation[1])) || !all(isfinite(rotation[2]))
      || !all(isfinite(translation)) || any(abs(translation) > MAX_TRANSLATION) || !(scale < MAX_SCALE)
      || ((job.w & PLACE_GRASS) != 0u && !GrassInScene(position))) {
    return false;
  }
  key = PlaceKey(record, translation, (job.w & PLACE_GRASS) != 0u);
  // InstanceID (the record) and mask (its group; 0 hidden); the frame drawn and the flags; the BLAS (its moving bit
  // cleared).
  // A card's too [NV: dx12_forest_ray_tracing forest_6_write_instances.comp.hlsl:259]: its micromaps' open parts stay open under it.
  const uint flags = INSTANCE_CULL_DISABLE
                     | (((job.w & PLACE_CARD) != 0u)      ? INSTANCE_FORCE_OPAQUE
                        : ((job.w & PLACE_FOLIAGE) != 0u) ? 0u
                        : ((job.w & PLACE_THIN) != 0u)    ? INSTANCE_FORCE_NON_OPAQUE
                                                          : INSTANCE_FORCE_OPAQUE);
  // A fading tree's swaying copy is left out (rt_compact), this one stands or goes by its share.
  const bool hidden = (job.w & PLACE_HIDDEN) != 0u && !((sway_flags & SWAY_CUT) != 0u && share < 1.f)
                      && ((sway_flags & SWAY_CUT) == 0u || (job.w & PLACE_SWAYS_WHOLE) != 0u
                          || SwayTraced(position, view_projection[0], view_projection[1], view_projection[3], sway_range, sway_flags));
  const uint mask = (job.w & PLACE_CARD) != 0u        ? CARD_INSTANCE
                    : hidden                         ? (((job.w & PLACE_GRASS) != 0u) ? GRASS_STILL_INSTANCE : 0u)
                    : ((job.w & PLACE_GRASS) != 0u)  ? GRASS_INSTANCE
                    : ((job.w & PLACE_CUT_OUT) != 0u) ? CUT_OUT_INSTANCE
                    : ((job.w & PLACE_FOLIAGE) != 0u) ? LEAF_INSTANCE
                                                      : (SOLID_INSTANCE | (((job.w & PLACE_TABLE_CLOTH) != 0u) ? TABLE_CLOTH_INSTANCE : 0u));
  row0 = asuint(float4(rotation[0], translation.x));
  row1 = asuint(float4(rotation[1], translation.y));
  row2 = asuint(float4(rotation[2], translation.z));
  tail = uint4(record | (mask << 24), (frame & DRAWN_FRAMES) | (flags << 24), blas.x & ~0xFFu, blas.y);
  return true;
}

// A kept instance (the last dispatch's desc `index`): its desc now, its key and what the count pass asks of it (grass, a far tree's
// cards, its mesh undrawn, its BLAS's origin in the world); false: not kept.
bool KeptInstance(uint index, out uint4 row0, out uint4 row1, out uint4 row2, out uint4 tail, out uint2 key, out bool grass, out bool card,
                  out bool undrawn, out float4 place) {
  row0 = 0u;
  row1 = 0u;
  row2 = 0u;
  tail = 0u;
  key = 0u;
  grass = false;
  card = false;
  undrawn = false;
  place = 0.f;
  if (index < state.Load(STATE_CPU_BEFORE) || index >= state.Load(STATE_BEFORE) || index >= max_instances) return false;
  const uint4 before = instances_before.Load4(index * 64u + 48u);
  const uint record = before.x & FRAME_MASK;
  const uint unseen_frames = UnseenFrames(before.y);
  if ((before.z | before.w) == 0u || record >= record_count || unseen_frames > recent_frames) return false;
  const uint2 blas = RecordBlas(record, card);
  if (card && (sway_flags & PLACE_CARDS) == 0u) return false;
  const bool own_motion = (sway_flags & PLACE_OWN_MOTION) != 0u;
  grass = (blas.x & 2u) != 0u;
  if ((blas.x | blas.y) == 0u || (blas.x & 1u) != 0u || (grass && unseen_frames > GRASS_KEPT_FRAMES)
      || (((blas.x & 16u) != 0u || (own_motion && (blas.x & 64u) != 0u)) && unseen_frames > MOVED_KEPT_FRAMES)) {
    return false;
  }
  row0 = instances_before.Load4(index * 64u);
  row1 = instances_before.Load4(index * 64u + 16u);
  row2 = instances_before.Load4(index * 64u + 32u);
  // Its rows place the BLAS (its first instance in world space): its origin there, the build's, where they put it.
  const float4 origin = float4(build_rows[record * 3u].w, build_rows[record * 3u + 1u].w, build_rows[record * 3u + 2u].w, 1.f);
  place = float4(dot(asfloat(row0), origin), dot(asfloat(row1), origin), dot(asfloat(row2), origin), 1.f);
  // The frame drew none of its mesh, or placed all of it: not placed again means not drawn there.
  undrawn = (blas.x & 4u) == 0u || (blas.x & 8u) != 0u;
  if (grass && !GrassInScene(place.xyz)) return false;
  // Not while its mesh rests its turn: one that comes back into view was undrawn for as long as it was away, and is placed at the turn.
  if ((undrawn || (unseen_frames > KEPT_IN_VIEW_FRAMES && (!own_motion || (blas.x & 128u) == 0u))) && any(view_projection[3] != 0.f)) {
    const float4 box_low = kept_boxes[record * 2u];
    bool in_view;
    if (own_motion && !grass && box_low.w != 0.f) {
      // The box is in the mesh's own space, the desc's rows place the BLAS, built where the first instance stood: that one's rows first.
      const float3x4 own_rows = float3x4(build_rows[record * 3u], build_rows[record * 3u + 1u], build_rows[record * 3u + 2u]);
      const float4 at0 = asfloat(row0);
      const float4 at1 = asfloat(row1);
      const float4 at2 = asfloat(row2);
      in_view = BoxInView(box_low.xyz, kept_boxes[record * 2u + 1u].xyz, mul(at0.xyz, own_rows) + float4(0.f, 0.f, 0.f, at0.w),
                          mul(at1.xyz, own_rows) + float4(0.f, 0.f, 0.f, at1.w), mul(at2.xyz, own_rows) + float4(0.f, 0.f, 0.f, at2.w), view_projection);
    } else {
      in_view = NearView(place, view_projection[0], view_projection[1], view_projection[3], 0.f);
    }
    if (in_view) return false;
  }
  key = PlaceKey(record, asfloat(uint3(row0.w, row1.w, row2.w)), grass);
  uint drawn = before.y;
  // One that was fading keeps the group and the share it was drawn with, the game's last word on it, as its place. Its few bits of the frame:
  // its count stops at half of them (past that it goes with its mesh, by the whole count).
  if ((drawn & FADE_MARK) != 0u) {
    if (unseen_frames > FADE_FRAMES / 2u) drawn = (drawn & ~FADE_FRAMES) | ((frame - FADE_FRAMES / 2u) & FADE_FRAMES);
    tail = uint4(before.x, drawn, blas.x & ~0xFFu, blas.y);
    return true;
  }
  const uint kept_mask = card                                                    ? CARD_INSTANCE
                         : grass                                                 ? GRASS_INSTANCE
                         : ((blas.x & 32u) != 0u)                                ? CUT_OUT_INSTANCE
                         : ((((before.y >> 24) & INSTANCE_SOLIDS) != 0u) ? (SOLID_INSTANCE | ((before.x >> 24) & TABLE_CLOTH_INSTANCE)) : LEAF_INSTANCE);
  tail = uint4(record | (kept_mask << 24), drawn, blas.x & ~0xFFu, blas.y);
  return true;
}

#if defined(BODIES)
// The key's slot in the table + 1 (Claim's word; 0: this frame put nothing at it).
uint SlotWord(uint2 key) {
  uint slot = key.x & (table_entries - 1u);
  [loop]
  for (uint probe = 0u; probe < 32u; ++probe) {
    const uint found = state.Load(STATE_TABLE + slot * 4u);
    if (found == key.x && scratch.Load(ScratchChecks() + slot * 4u) == key.y) return slot + 1u;
    if (found == 0u) return 0u;
    slot = (slot + 1u) & (table_entries - 1u);
  }
  return 0u;
}

// Where the count pass put the desc of the item `lane` of `group`, as MODE_WRITE finds its own (there in place: as a call it changed
// the bytes of the build without BODIES). False: it is no owner, or past the room.
bool WrittenPlace(uint group, uint lane, out uint written) {
  written = 0u;
  const uint4 group_owners = scratch.Load4(ScratchGroups() + group * 16u);
  if (((((lane < 32u) ? group_owners.x : group_owners.y) >> (lane & 31u)) & 1u) == 0u) return false;
  const uint before = (lane < 32u) ? countbits(group_owners.x & ((1u << lane) - 1u))
                                   : countbits(group_owners.x) + countbits(group_owners.y & ((1u << (lane - 32u)) - 1u));
  written = first_instance + scratch.Load(ScratchBlocks() + (group / 64u) * 16u + 8u) + group_owners.w + before;
  return written < max_instances;
}
#endif

// A group's values in `shared_values` (one a thread) turned into their exclusive prefix sums; their total. Every thread of
// the group calls it.
groupshared uint shared_values[64];
groupshared uint shared_total;
uint ScanShared(uint lane) {
  GroupMemoryBarrierWithGroupSync();
  if (lane == 0u) {
    uint running = 0u;
    for (uint index = 0u; index < 64u; ++index) {
      const uint value = shared_values[index];
      shared_values[index] = running;
      running += value;
    }
    shared_total = running;
  }
  GroupMemoryBarrierWithGroupSync();
  return shared_total;
}

groupshared uint shared_mask[2];
groupshared bool shared_last;

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint index = id.x + id.y * (65535u * 64u);  // rows of 65535 groups (D3D12's most along x)
  const uint item_count = ItemCount();
  const uint group_count = (item_count + 63u) / 64u;
  const uint block_count = (group_count + 63u) / 64u;
  const uint lane = id.x & 63u;
  const uint group = index / 64u;
  const uint block = group / 64u;
  if ((mode & MODE_MASK) == MODE_CLEAR) {
    if (index == 0u) {
      state.Store(STATE_BEFORE, min(state.Load(STATE_WRITTEN), max_instances));
      state.Store(STATE_CPU_BEFORE, state.Load(STATE_CPU));
      state.Store(STATE_WRITTEN, first_instance);
      state.Store(STATE_CPU, first_instance);
      scratch.Store(ScratchBlocks() + block_count * 16u, 0u);
      scratch.Store2(ScratchCards(), uint2(0u, 0u));
    }
    if (index < table_entries / 4u) {
      state.Store4(STATE_TABLE + index * 16u, uint4(0u, 0u, 0u, 0u));
      scratch.Store4(SCRATCH_OWNERS + index * 16u, uint4(0u, 0u, 0u, 0u));
      scratch.Store4(ScratchChecks() + index * 16u, uint4(0u, 0u, 0u, 0u));
    }
    if (index < block_count) scratch.Store4(ScratchBlocks() + index * 16u, uint4(0u, 0u, 0u, 0u));
    if (index >= first_instance && index < max_instances) {
      [unroll]
      for (uint part = 0u; part < 64u; part += 16u) {
        instances_written.Store4(index * 64u + part, uint4(0u, 0u, 0u, 0u));
      }
    }
#if defined(RT_HIT_MATERIALS)
    // The CPU's instances have none: where they stand now the last but one dispatch may have placed one that had.
    if (index < first_instance) entries_written[((mode & HALF_WRITTEN) != 0u ? table_entries / 2u : 0u) + index].surface = 0u;
#endif
    return;
  }
  // MODE_FILL: the descs past the written ones as mask-0 copies of the first (no ray meets them). The null BLAS of the
  // clear is legal and inactive (DirectX-Specs Raytracing.md "Inactive primitives and instances"), but WARP
  // 10.0.26100.9818 and NuGet 1.0.23.0 read every desc's BLAS box with no null test (LoadInstancesImpl ->
  // BVHReadBoundingBox: C0000005 at d3d10warp+0x3036BC; scratch\warp_\handback.md, R-578 / R-708). Ours, WARP only: on
  // GPUs the copies would stay in the BVH. No desc written (no CPU desc, no placed one): the tail stays null and WARP
  // still faults there.
  if ((mode & MODE_MASK) == MODE_FILL) {
    const uint written = state.Load(STATE_WRITTEN);
    if (written == 0u || index < written || index >= max_instances) return;
    instances_written.Store4(index * 64u, instances_written.Load4(0u));
    instances_written.Store4(index * 64u + 16u, instances_written.Load4(16u));
    instances_written.Store4(index * 64u + 32u, instances_written.Load4(32u));
    const uint4 tail = instances_written.Load4(48u);
    instances_written.Store4(index * 64u + 48u, uint4(tail.x & 0x00FFFFFFu, tail.yzw));
    return;
  }
  // The rows of 65535 groups end past the items in whole groups (the count pass's syncs: none returns alone before them).
  if (group >= group_count) return;
  const uint item = index;
  uint4 row0;
  uint4 row1;
  uint4 row2;
  uint4 tail;
  uint2 key;
  if ((mode & MODE_MASK) == MODE_CLAIM) {
    if (item >= item_count) return;
    uint slot_word = 0u;
    if (item < instance_count) {
      uint job_flags;
      float3 position;
      float share;
      if (DrawnInstance(item, row0, row1, row2, tail, key, job_flags, position, share)) {
        if ((job_flags & PLACE_LISTED) != 0u) {
          slot_word = ITEM_UNSLOTTED;
        } else {
          slot_word = Claim(key, item);
        }
        // Every drawn instance's moves and places (its duplicates' too: the same cells, whichever owns the key).
        if (MovedByNeighbours() && (job_flags & (PLACE_GRASS | PLACE_FOLIAGE)) == 0u) {
          Insert(MovedKey(tail.x & FRAME_MASK, int2(floor(position.xz / MOVED_CELL_METRES))));
        }
        const bool card = (job_flags & PLACE_CARD) != 0u;
        const int3 cell = int3(floor(position * 20.f));
        if ((sway_flags & PLACE_ONE_AT_A_PLACE) != 0u && (job_flags & (PLACE_GRASS | PLACE_CARD)) == 0u) Insert(ThingKey(cell));
        if ((sway_flags & PLACE_CARDS) != 0u && (job_flags & PLACE_GRASS) == 0u && (card || share > 0.5f)) {
          Insert(TreeKey(!card ? TREE_MESH : (share >= 0.5f) ? TREE_CARD : TREE_FADING_CARD, cell));
        }
      }
    } else {
      bool grass;
      bool card;
      bool undrawn;
      float4 place;
      if (KeptInstance(state.Load(STATE_CPU_BEFORE) + (item - instance_count), row0, row1, row2, tail, key, grass, card, undrawn, place)) {
        slot_word = Claim(key, item);
        if ((sway_flags & PLACE_CARDS) != 0u && !grass && !card) Insert(TreeKey(TREE_MESH, int3(floor(place.xyz * 20.f))));
      }
    }
    scratch.Store(ScratchItems() + item * 4u, slot_word);
    return;
  }
  if ((mode & MODE_MASK) == MODE_COUNT) {
    bool owner = false;
    if (item < item_count) {
      const uint slot_word = scratch.Load(ScratchItems() + item * 4u);
      owner = slot_word == ITEM_UNSLOTTED || (slot_word != 0u && scratch.Load(SCRATCH_OWNERS + (slot_word - 1u) * 4u) == ~item);
    }
    if (owner && item < instance_count && (sway_flags & PLACE_CARDS) != 0u) {
      uint job_flags;
      float3 position;
      float share;
      DrawnInstance(item, row0, row1, row2, tail, key, job_flags, position, share);
      if ((job_flags & PLACE_GRASS) == 0u) {
        const bool card = (job_flags & PLACE_CARD) != 0u;
        if (card ? (share < 0.5f) : (share <= 0.5f)) owner = !TreeNear(card ? TREE_MESH : TREE_CARD, position);
      }
    }
    if (owner && item >= instance_count) {
      // A kept one goes where the frame placed another mesh (within 2.5 cm) while it wasn't: the game draws another level
      // of detail of the thing there, or what is left of it. Off-screen nothing else says so, and both stayed until the
      // scene ended. One placed lately and not again, beside one of its mesh placed now: moved.
      bool grass;
      bool card;
      bool undrawn;
      float4 place;
      KeptInstance(state.Load(STATE_CPU_BEFORE) + (item - instance_count), row0, row1, row2, tail, key, grass, card, undrawn, place);
      if ((sway_flags & PLACE_CARDS) != 0u && !grass) owner = !TreeNear(card ? TREE_MESH : TREE_CARD, place.xyz);
      if (owner && (sway_flags & PLACE_ONE_AT_A_PLACE) != 0u && !grass && undrawn) {
        const int3 cell = int3(floor(place.xyz * 20.f - 0.5f));
        [loop]
        for (uint corner = 0u; corner < 8u && owner; ++corner) {
          if (InTable(ThingKey(cell + int3(corner & 1u, (corner >> 1) & 1u, corner >> 2)))) owner = false;
        }
      }
      if (owner && MovedByNeighbours() && !grass && !card && ((tail.y >> 24) & INSTANCE_SOLIDS) != 0u
          && UnseenFrames(tail.y) <= KEPT_IN_VIEW_FRAMES) {
        const int2 cell = int2(floor(place.xz / MOVED_CELL_METRES));
        [loop]
        for (int x = -1; x <= 1 && owner; ++x) {
          [loop]
          for (int z = -1; z <= 1 && owner; ++z) {
            if (InTable(MovedKey(tail.x & FRAME_MASK, cell + int2(x, z)))) owner = false;
          }
        }
      }
    }
    if (lane < 2u) shared_mask[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (owner) InterlockedOr(shared_mask[lane / 32u], 1u << (lane & 31u));
    GroupMemoryBarrierWithGroupSync();
    // Its owners counted, then (the last group of its block) the block's groups' places and its owners counted, then (the
    // last block) the blocks' places and the descs written.
    if (lane == 0u) {
      scratch.Store3(ScratchGroups() + group * 16u, uint3(shared_mask[0], shared_mask[1], countbits(shared_mask[0]) + countbits(shared_mask[1])));
      DeviceMemoryBarrier();
      uint counted;
      scratch.InterlockedAdd(ScratchBlocks() + block * 16u, 1u, counted);
      shared_last = counted + 1u == min(group_count - block * 64u, 64u);
    }
    GroupMemoryBarrierWithGroupSync();
    if (!shared_last) return;
    DeviceMemoryBarrier();
    const uint in_block = block * 64u + lane;
    shared_values[lane] = (in_block < group_count) ? scratch.Load(ScratchGroups() + in_block * 16u + 8u) : 0u;
    const uint block_total = ScanShared(lane);
    if (in_block < group_count) scratch.Store(ScratchGroups() + in_block * 16u + 12u, shared_values[lane]);
    if (lane == 0u) scratch.Store(ScratchBlocks() + block * 16u + 4u, block_total);
    DeviceMemoryBarrierWithGroupSync();
    if (lane == 0u) {
      uint counted;
      scratch.InterlockedAdd(ScratchBlocks() + block_count * 16u, 1u, counted);
      shared_last = counted + 1u == block_count;
    }
    GroupMemoryBarrierWithGroupSync();
    if (!shared_last) return;
    DeviceMemoryBarrier();
    // Each thread a run of blocks: its run's total, the runs' places, then each block's.
    const uint run = (block_count + 63u) / 64u;
    uint run_total = 0u;
    for (uint at = lane * run; at < min((lane + 1u) * run, block_count); ++at) run_total += scratch.Load(ScratchBlocks() + at * 16u + 4u);
    shared_values[lane] = run_total;
    const uint total = ScanShared(lane);
    uint running = shared_values[lane];
    for (uint at = lane * run; at < min((lane + 1u) * run, block_count); ++at) {
      scratch.Store(ScratchBlocks() + at * 16u + 8u, running);
      running += scratch.Load(ScratchBlocks() + at * 16u + 4u);
    }
    if (lane == 0u) state.Store(STATE_WRITTEN, first_instance + total);
    return;
  }
  // MODE_WRITE: an owner's desc at the place of its group's and block's owners before it.
  if (item >= item_count) return;
#if defined(BODIES)
  // An item that owns no desc is the thing its key's owner stands for: a second draw at one place, or last frame's desc of a thing
  // drawn again now. So a drawn one says where its record's thing is, a kept one links last frame's place to this one's.
  uint slot_word = scratch.Load(ScratchItems() + item * 4u);
  const uint cpu_before = state.Load(STATE_CPU_BEFORE);
  const uint last = cpu_before + (item - instance_count);  // a kept one's
  if (slot_word == 0u && item >= instance_count && last < min(state.Load(STATE_BEFORE), max_instances)) {
    // Not kept (KeptInstance: in view while its mesh is drawn whole, or of a mesh drawn moving), but it is there where this frame drew it
    // again. Of a row that moves up by one the add-on's answers speak later (rt_body_links.hlsl).
    const uint mesh = instances_before.Load(last * 64u + 48u) & FRAME_MASK;
    bool card = false;
    uint2 blas = 0u;
    if (mesh < record_count) blas = RecordBlas(mesh, card);
    if ((blas.x | blas.y) != 0u) {
      const float3 stood = asfloat(uint3(instances_before.Load(last * 64u + 12u), instances_before.Load(last * 64u + 28u), instances_before.Load(last * 64u + 44u)));
      slot_word = SlotWord(PlaceKey(mesh, stood, (blas.x & 2u) != 0u));
    }
  }
  if (slot_word != 0u) {
    const uint owner = (slot_word == ITEM_UNSLOTTED) ? item : ~scratch.Load(SCRATCH_OWNERS + (slot_word - 1u) * 4u);
    uint place;
    if (owner < item_count && WrittenPlace(owner / 64u, owner & 63u, place)) {  // not at a key of another kind (MovedKey, ThingKey)
      const uint jobs = record_count * 8u;
      if (item < instance_count) {
        const uint job = jobs + DrawnJob(jobs, item) * 32u;
        const uint3 body = table.Load3(job + 20u);
        const uint record = body.x + (item - table.Load(job));
        if (body.x != BODY_NONE && record < BODY_RIGID_ROOM) {
          body_map_out.Store(BodyRigidAt(body.z, record), place | body.y);
        }
      } else {
        uint owner_mesh = BODY_NONE;
        if (owner >= instance_count) {
          owner_mesh = instances_before.Load((cpu_before + (owner - instance_count)) * 64u + 48u) & FRAME_MASK;
        } else {
          const uint job = jobs + DrawnJob(jobs, owner) * 32u;
          if (table.Load(job + 24u) == 0u) owner_mesh = table.Load(job + 16u);
        }
        // The key is a hash: linked where it is the same mesh, with the triangles it had.
        if (owner_mesh == (instances_before.Load(last * 64u + 48u) & FRAME_MASK)) BodyLink(last, place);
      }
    }
  }
#endif
  const uint4 group_owners = scratch.Load4(ScratchGroups() + group * 16u);
  if (((((lane < 32u) ? group_owners.x : group_owners.y) >> (lane & 31u)) & 1u) == 0u) return;
  const uint before = (lane < 32u) ? countbits(group_owners.x & ((1u << lane) - 1u))
                                   : countbits(group_owners.x) + countbits(group_owners.y & ((1u << (lane - 32u)) - 1u));
  const uint written = first_instance + scratch.Load(ScratchBlocks() + block * 16u + 8u) + group_owners.w + before;
  if (written >= max_instances) return;
  bool stands_whole = false;  // its card is not there: all of it stands for the tree, whatever the game shows of it
  if (item < instance_count) {
    uint job_flags;
    float3 position;
    float share;
    DrawnInstance(item, row0, row1, row2, tail, key, job_flags, position, share);
    stands_whole = share > 0.5f && share < 1.f && (job_flags & (PLACE_CARD | PLACE_GRASS)) == 0u && TreeNear(TREE_FADING_CARD, position);
#if defined(RT_HIT_MATERIALS)
    // A tree whose far tree card is in the rays stands whole or not at all, one of the two at a place [NV: dx12_forest_ray_tracing
    // forest_2_update_groups.comp.hlsl:60-134, a hard change]: what the game fades of it is no hole.
    if (share == 1.f) FadeDrawn(job_flags, tail);
#endif
  } else {
    bool grass;
    bool card;
    bool undrawn;
    float4 place;
    KeptInstance(state.Load(STATE_CPU_BEFORE) + (item - instance_count), row0, row1, row2, tail, key, grass, card, undrawn, place);
  }
  if ((tail.x >> 24) == CARD_INSTANCE) {
    const uint record = tail.x & FRAME_MASK;
    scratch.InterlockedAdd(ScratchCards(), 1u);
    scratch.InterlockedMax(ScratchCards() + 4u, asuint(0.5f * length(kept_boxes[record * 2u + 1u].xyz - kept_boxes[record * 2u].xyz) * length(asfloat(row1.xyz))));
  }
  instances_written.Store4(written * 64u, row0);
  instances_written.Store4(written * 64u + 16u, row1);
  instances_written.Store4(written * 64u + 32u, row2);
  instances_written.Store4(written * 64u + 48u, tail);
#if defined(RT_HIT_MATERIALS)
  const uint room = table_entries / 2u;
  const bool second_half = (mode & HALF_WRITTEN) != 0u;
  const uint to = (second_half ? room : 0u) + written;
  if (item < instance_count) {
    HitEntry entry = (HitEntry)0;
    entry.rows = drawn_rows;
    if (drawn_surface != 0u) {
      entry.surface = HIT_SURFACE_BESIDE;
      if (drawn_values != NO_INSTANCE_VALUES) {
        for (uint i = 0u; i < 4u; ++i) entry.instance[i] = hit_instance_values[(drawn_values + drawn_place) * 4u + i];
        if (stands_whole) entry.instance[0].y = 0u;  // a tree's fade (rt_rows_tree_values): only its rows have a share
      }
      own_surfaces_written[to] = hit_surfaces[drawn_surface];
    }
    entries_written[to] = entry;
  } else {
    const uint from = (second_half ? 0u : room) + state.Load(STATE_CPU_BEFORE) + (item - instance_count);
    entries_written[to] = entries_written[from];
    own_surfaces_written[to] = own_surfaces_written[from];
  }
#endif
}
