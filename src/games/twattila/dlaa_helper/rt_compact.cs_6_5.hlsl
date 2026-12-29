/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray tracing's compact draws (bridge v16, dlaa_helper/rt_d3d12.hpp): the addon streamed each draw's
// vertices once, in its cluster set's order (a block per instance). A group per cluster of a draw's instance: its first
// thread writes the cluster's arguments (RTX Mega Geometry; geometry index: the cluster's), its record and the place of its
// corners (rt_corner_places.h), a thread per triangle, for the set's micromap bake, the first instance's UVs (rt_scene_data.hlsli). The first
// `templated_clusters` clusters (draws' whose set has templates) are instantiated from their template with their vertices in the vertex buffer (32 bytes of
// arguments each), at places of their own (8 bytes each, behind all the arguments that run has room for: its draw's address and its
// set's blocks and offsets, R-2514); the others are built from their triangles' 8-bit indices in the set's pool (64 bytes each, after
// `built_arguments` bytes). A swaying placed draw's instance SwayTraced turns down (rt_sway.hlsli), grass's past
// InViewRange, or a unit's (RT_UNIT, no rows: its block's first vertex) past Units Ray Tracing Range: its clusters'
// arguments marked in their last word (rt_sway.cs_6_5.hlsl leaves them out), its triangles not written (but its first
// instance's: the set's micromap bake reads those UVs). A soldier's cut (RT_SEVERED): a cluster with a cut corner asks at a ray's hit
// (rt_scene.hlsli AlphaPasses), one with nothing left is left out as those are, and goes empty at its first corner where the corners are the helper's own.
// A cluster with a garbage triangle (rt_scene.hlsli) is built from its triangles in this frame, with a list of its own in which that
// triangle has one index three times: then it is none and its corners don't count, and its number stays used up (DirectX-Specs
// Raytracing2.md:257, :961), so records, corners, UVs, micromaps and motion stay right. A template's list is fixed and each corner it
// uses must be finite (:265). NVIDIA's caller of that build, places = base + the most bytes of one x its number: vk_animated_clusters
// 497b6d0 renderer_raytrace_clusters.cpp:1021-1050, :1086-1142. SCENE_DROP (recorder builds' drop tool, rt_drop.cs_6_5.hlsl's far): the
// swaying copies past `drop_far` metres of the camera left out the same way. BODIES: a soldier's clusters are linked to his own of last
// frame's scene (rt_body_map.h).
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_compact.h -Vn RT_COMPACT.
#define SCENE_GROUP 128
#include "./rt_compact_draws.h"
#include "./rt_scene_data.hlsli"
#include "./rt_sway.hlsli"
#if defined(BODIES)
#include "./rt_body_map.hlsli"
#endif

// The cluster sets: each its clusters (first vertex in the block, vertices, first triangle, triangles), then its
// triangles (three bytes each: vertices of their cluster).
ByteAddressBuffer sets : register(t0);
// RT_DRAW_ROWS per draw: its first cluster (of the request's), first vertex, its set's place in the pool (bytes) and clusters;
// its block's vertices, its set's triangles, its first triangle's number (rt_corner_places.h), its first instance's UVs' offset (NO_UVS: no bake reads them); its record's mask's
// id | flags << 16, its index for the garbage count, its bridge flags, its set's first template; a swaying placed
// draw's instances' rows (four texels each, RT_ROWS_IN_PIECE; NO_ROWS: none), its alpha cut-off, with BODIES its first instance's record of the
// add-on's (BODY_NONE: none) and its set's number; RT_DRAW_PLACE; RT_DRAW_MICROMAPS; RT_DRAW_BLOCK; behind them all
// RT_DRAW_HEAD.
StructuredBuffer<uint4> draws : register(t8);
ByteAddressBuffer rows_streamed : register(t7);  // the placed draws' rows, 16 bytes a texel
// Each template's cluster's first block in an instance of its set. In rt_scene.hlsli's position_pool's slot, which this pass writes
// (u0, space1) and never reads.
ByteAddressBuffer template_offsets : register(t18);
// rt_cluster_places.hpp ArgumentsLayout: NVAPI's INSTANTIATE_TEMPLATE_ARGS (32 bytes each), their places, then from `built_arguments` its
// TRIANGLE_CLUSTER_ARGS (64 bytes each); the repaired clusters' part behind all.
RWByteAddressBuffer cluster_args : register(u8);

cbuffer Dispatch : register(b1) {
  uint draw_count;
  uint cluster_count;
  uint first_record;  // the units' instance's InstanceID (a cluster's record: its geometry index past it)
  uint body_list;  // BODIES: which of body_map's lists by record is this frame's
  uint2 sets_address;  // the pool's GPU address (low, high)
};

cbuffer Templates : register(b2) {
  uint2 templates_address;  // the templates' pool (low, high)
  uint template_bytes;      // a template's place
  uint templated_clusters;  // the first clusters, instantiated
  uint built_arguments;     // where the triangles' arguments start (bytes)
  uint sway_flags;          // rt_sway.hlsli; its high 16 bits Units Ray Tracing Range (a half float; 0: any)
  float sway_range;
  float grass_range;        // Grass Ray Tracing Range (rt_sway.hlsli GrassInRange; 0: any)
  float4 sway_view[3];  // the view-projection's rows 0, 1 and 3
};

#if defined(SCENE_DROP)
cbuffer Drop : register(b0) {
  float3 drop_camera;
  float drop_far;
};
#endif

static const uint NO_ROWS = 0xFFFFFFFFu;
static const uint NO_TWIN = 0xFFFFFFFFu;
static const uint DRAW_GRASS = 64u;  // dlaa_bridge.h RT_GRASS, in a draw's bridge flags
static const uint DRAW_UNIT = 2048u;  // RT_UNIT
static const uint PLACE_CARDS = 64u;  // rt_place.cs_6_5.hlsl: a fading tree's still copy stands or goes by its share, its swaying copy is left out
static const uint SWAY_TREES_WHOLE = 128u;  // with PLACE_CARDS: the trees sway at any distance (rt_d3d12.hpp sways_whole), only their share is asked
static const uint INDEX_FORMAT_8BIT = 1u;  // NVAPI's cluster index formats
static const uint INDEX_FORMAT_32BIT = 4u;
static const uint GEOMETRY_NO_DUPLICATE_ANYHIT = 1u << 30;  // and geometry flags
static const uint GEOMETRY_OPAQUE = 1u << 31;
// What a triangle says of its man's cut: a corner of it is cut, something of it stands (0: no triangle here).
static const uint CORNER_CUT = 1u;
static const uint STANDS = 2u;
groupshared uint staged_cut[SCENE_GROUP];
static const uint BAD_CLUSTERS = 68u;  // left_out's word
static const uint NONE = 0xFFFFFFFFu;

// The group's cluster: its garbage triangles, the corners its good ones use (a bit each), its list (three bytes a triangle).
groupshared uint garbage_count;
groupshared uint corners_used[4];
groupshared uint staged_list[SCENE_GROUP];
// Its number among the clusters to repair, which is its list's and its corners', and, one from templates, among those built once more.
// Two numbers: the second is only given behind a first within the room, so all below that count have their arguments.
groupshared uint repair_place;
groupshared uint repair_argument;

// The word `offset` bytes into an instance's rows.
uint RowsWord(uint rows, uint instance, uint offset) {
  const uint word = ((rows & ~RT_ROWS_IN_PIECE) + (instance * 4u)) * 16u + offset;
  if ((rows & RT_ROWS_IN_PIECE) != 0u) return vertices_written.Load(word);
  return rows_streamed.Load(word);
}

// Where an instance stands: its rows' translation, as rt_place reads it.
float3 PlacedAt(uint rows, uint instance) {
  return asfloat(uint3(RowsWord(rows, instance, 12u), RowsWord(rows, instance, 28u), RowsWord(rows, instance, 44u)));
}

// `bytes` past the GPU address `base`.
uint2 Address(uint2 base, uint bytes) {
  const uint low = base.x + bytes;
  return uint2(low, base.y + ((low < base.x) ? 1u : 0u));
}

// A cluster's number and geometry flags: cloth each hit once, what a ray asks about none, the rest solid (rt_d3d12.hpp GeometryFlags).
uint IdFlags(uint cluster, uint record_flags, bool cut) {
  if ((record_flags & RECORD_THIN) != 0u) return cluster | GEOMETRY_NO_DUPLICATE_ANYHIT;
  return cluster | ((cut || (record_flags & RECORD_MASKED) != 0u) ? 0u : GEOMETRY_OPAQUE);
}

// A built cluster's triangles, vertices, position bits it is built without and index format (nvapi.h TRIANGLE_CLUSTER_ARGS' third word).
uint BuiltCounts(uint4 desc) {
  return desc.w | (desc.y << 9) | (CLUSTER_POSITION_BITS << 18) | (INDEX_FORMAT_8BIT << 24);
}

// A cluster's arguments (from `template_place`, or built from its triangles), its record and the place of its corners. `cut`: a corner of
// it is, so its rays ask: the flag in a built one's arguments [NV: vk_lod_clusters 5da505b stream_update_scene.comp.glsl:221,
// render_rayquery.glsl:50-66], an instantiated one's template [NV: vk_tessellated_clusters 6cebbf7
// cluster_classify_combined_lowtess.comp.glsl:316, :431]. `drops`: marked for rt_sway to leave out. `place`: its
// draw's RT_DRAW_PLACE, one for both of its set's templates. `vertices_address`: `first_vertex`'s, on the card.
void WriteCluster(uint cluster, uint template_place, uint instance, uint set_cluster, uint4 place,
                  uint4 desc, uint4 block, uint4 kind, uint cutoff, uint first_vertex, uint2 vertices_address, uint first_triangle, uint corners,
                  bool cut, bool drops) {
  const bool masked = ((kind.x >> 16) & RECORD_MASKED) != 0u;
  // The last word is the high half of a 64-bit stride (nvapi.h: the vertices', a built one's micromap indices' address): only with
  // rt_sway behind this pass (SWAY_CUT) may it be 1, which that takes out again.
  const uint last_word = drops ? 1u : 0u;
  if (cluster < templated_clusters) {
    // Its cluster id and geometry index past the template's (0), the template, its vertices (16-byte stride).
    const uint arguments = cluster * 32u;
    cluster_args.Store4(arguments, uint4(cluster, cluster, Address(templates_address, template_place * template_bytes)));
    cluster_args.Store4(arguments + 16u, uint4(vertices_address, 16u, last_word));
    const uint instance_blocks = instance * place.z;
    const uint blocks = instance_blocks + template_offsets.Load((kind.w + set_cluster) * 4u);
    uint2 address = Address(place.xy, blocks << 7u);
    address.y += blocks >> 25u;
    cluster_args.Store2(draws[RT_DRAW_HEAD].x * 32u + cluster * 8u, address);
  } else {
    const uint arguments = built_arguments + (cluster - templated_clusters) * 64u;
    cluster_args.Store4(arguments, uint4(cluster, 0u, BuiltCounts(desc), IdFlags(cluster, kind.x >> 16, cut)));
    cluster_args.Store4(arguments + 16u, uint4(1u | (16u << 16), 0u, Address(sets_address, corners)));
    cluster_args.Store4(arguments + 32u, uint4(vertices_address, 0u, 0u));
    cluster_args.Store4(arguments + 48u, uint4(0u, 0u, 0u, last_word));
  }
  records_written[first_record + cluster] = uint4(NO_UVS, block.z + first_triangle, kind.x,
                                                  (masked ? cutoff : 0u) | (cut ? RECORD_SEVERED : 0u));
#if defined(MUTANT_PLACE_OF_SET)
  position_pool_written.Store2(CORNER_PLACES_OFFSET + (first_record + cluster) * 8u, uint2(first_vertex, corners - desc.z * 3u));  // tests only
#else
  position_pool_written.Store2(CORNER_PLACES_OFFSET + (first_record + cluster) * 8u, uint2(first_vertex, corners));
#endif
}

#if defined(BODIES)
// A soldier's cluster with this number last frame, where he was in the rays with the same set (`body`: his draw's first record of the
// add-on's and its set's number). One left out is in no list; it and one with nothing left (`past` false) have no past: a light kept on
// him then would be lit where nothing stands.
void LinkBody(uint2 body, uint cluster, uint instance, uint in_set, bool left_out, bool past) {
  if (body.x == BODY_NONE) return;
  const uint number = BODY_CLUSTER | cluster;
  const uint record = body.x + instance;
  body_map_out.Store(BodyPairAt(number) + 4u, BODY_NONE);
  if (left_out || record >= BODY_SOLDIER_ROOM) return;
  if (in_set == 0u) {
    body_map_out.Store2(BodySoldierAt(body_list, record), uint2(number, body.y));
  }
  const uint before = BodyAnswer(0u, record);
  if (past && before != 0u && before <= BODY_SOLDIER_ROOM) {
    const uint2 there = body_map_out.Load2(BodySoldierAt(1u - body_list, before - 1u));
    if (there.x != BODY_NONE && there.y == body.y) BodyLink(there.x + in_set, number);
  }
}
#endif

[numthreads(SCENE_GROUP, 1, 1)]
void main(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
  // Rows of 65535 groups (D3D12's most along x).
  const uint cluster = group.y * 65535u + group.x;
  if (cluster >= cluster_count) return;
  if (thread.x == 0u) {
    garbage_count = 0u;
    corners_used[0] = 0u;
    corners_used[1] = 0u;
    corners_used[2] = 0u;
    corners_used[3] = 0u;
    repair_place = NONE;
    repair_argument = NONE;
  }
  GroupMemoryBarrierWithGroupSync();
  uint low = 0u;
  uint high = draw_count - 1u;
  while (low < high) {
    const uint middle = (low + high + 1u) / 2u;
    if (draws[middle * RT_DRAW_ROWS].x <= cluster) {
      low = middle;
    } else {
      high = middle - 1u;
    }
  }
  const uint draw_row = low * RT_DRAW_ROWS;
  const uint4 draw = draws[draw_row];
  const uint4 block = draws[draw_row + 1u];
  const uint4 kind = draws[draw_row + 2u];
  const uint4 rest = draws[draw_row + 3u];
  const uint rows = rest.x;
  const uint4 clas_place = draws[draw_row + RT_DRAW_PLACE];
  const uint twin = clas_place.w;
  const uint local = cluster - draw.x;
  const uint instance = local / draw.w;
  bool left_out = false;
  if ((sway_flags & SWAY_CUT) != 0u && rows != NO_ROWS) {
    const float3 origin = PlacedAt(rows, instance);
    const bool grass = (kind.z & DRAW_GRASS) != 0u;
    left_out = ((grass || (sway_flags & SWAY_TREES_WHOLE) == 0u)
                && !SwayTraced(origin, sway_view[0], sway_view[1], sway_view[2], sway_range, sway_flags))
               || (grass && !GrassInRange(origin, sway_view[2], grass_range, sway_flags))
               || ((sway_flags & PLACE_CARDS) != 0u && !grass && asfloat(RowsWord(rows, instance, 60u)) > 0.f);
  } else if ((sway_flags & SWAY_CUT) != 0u && (sway_flags >> 16) != 0u && (kind.z & DRAW_UNIT) != 0u) {
    // A garbage corner says nothing about where he stands: he stays in, or one torn corner would take the whole soldier.
    const uint3 place = BuildCorner(draw.y + instance * block.x).xyz;
    left_out = !GarbageCorner(asfloat(place)) && !InViewRange(asfloat(place), sway_view[2], f16tof32(sway_flags >> 16));
  }
#if defined(SCENE_DROP)
  if (rows != NO_ROWS) left_out = left_out || distance(PlacedAt(rows, instance), drop_camera) > drop_far;
#endif
  const uint set_cluster = local - instance * draw.w;
  const uint4 desc = sets.Load4(draw.z + set_cluster * 16u);
  const uint first_vertex = draw.y + instance * block.x + desc.x;
  const uint2 vertices_address = Address(draws[draw_row + RT_DRAW_BLOCK].xy, (instance * block.x + desc.x) * 16u);
  const uint first_triangle = instance * block.y + desc.z;  // of the draw's
  const uint corners = draw.z + draw.w * 16u + desc.z * 3u;
  const bool masked = ((kind.x >> 16) & RECORD_MASKED) != 0u;
  const bool severs = Severs(kind.z, masked);
  const uint counts = BuiltCounts(desc);
  const uint4 room = draws[RT_DRAW_HEAD];
  const bool from_template = cluster < templated_clusters;
  const uint arguments = from_template ? cluster * 32u : built_arguments + (cluster - templated_clusters) * 64u;
  const bool written = !left_out || instance == 0u;
  // A copy left out says nothing about a cut, but last frame's addresses must not stand in its arguments. A soldier who may be cut
  // gets his behind the barrier.
  if (thread.x == 0u && (!severs || !written)) {
    WriteCluster(cluster, kind.w + set_cluster, instance, set_cluster, clas_place, desc, block, kind, rest.y, first_vertex, vertices_address, first_triangle, corners, false, left_out);
#if defined(BODIES)
    LinkBody(rest.zw, cluster, instance, set_cluster, left_out, true);
#endif
  }
  // The whole group at once, before its barrier: by what this pass never changes (StoreEmpty leaves a cluster's first corner as it is).
  if (!written) return;
  staged_list[thread.x] = 0u;
  uint3 vertex = 0u;
  uint state = 0u;
  if (thread.x < desc.w) {
    // Its three bytes, from the two words around them.
    const uint address = corners + thread.x * 3u;
    const uint2 words = sets.Load2(address & ~3u);
    const uint shift = (address & 3u) * 8u;
    const uint packed = (shift == 0u) ? words.x : ((words.x >> shift) | (words.y << (32u - shift)));
    const uint3 own = uint3(packed & 0xFFu, (packed >> 8) & 0xFFu, (packed >> 16) & 0xFFu);
    vertex = first_vertex + own;
    float3 fourth;
    const bool garbage_triangle = WriteTriangle(thread.x, vertex, (kind.z & CAPTURE_TERRAIN) == 0u, kind.y, NO_SLOT,
                                                (instance == 0u && block.w != NO_UVS) ? block.w + (first_triangle + thread.x) * 3u : NO_UVS, fourth);
    if (garbage_triangle) {
      InterlockedAdd(garbage_count, 1u);
      staged_list[thread.x] = own.x * 0x010101u;
    } else {
      [unroll]
      for (uint corner = 0u; corner < 3u; ++corner) InterlockedOr(corners_used[own[corner] / 32u], 1u << (own[corner] % 32u));
      staged_list[thread.x] = packed & 0xFFFFFFu;
    }
    if (severs) {
      const bool3 cut_corner = CutCorners(fourth, masked);
      // Garbage counts as standing: it is left out alone, not the cluster gone to a corner that may lie far off.
      const bool stands = garbage_triangle || !NothingLeft(cut_corner, masked);
      state = (any(cut_corner) ? CORNER_CUT : 0u) | (stands ? STANDS : 0u);
    }
  }
  if (severs) {
    staged_cut[thread.x] = state;
  }
  AllMemoryBarrierWithGroupSync();  // the list, staged_cut; the vertices (StoreEmpty)
  bool cut = false;
  if (severs) {
    // What the cluster's triangles say, a wave's lanes sharing the words.
    const uint lanes = WaveActiveCountBits(true);
    uint said = 0u;
    [loop]
    for (uint index = WavePrefixCountBits(true); index < desc.w; index += lanes) said |= staged_cut[index];
    said = WaveActiveBitOr(said);
    cut = (said & CORNER_CUT) != 0u;
    const bool gone = said == CORNER_CUT;
    if (thread.x == 0u) {
#if defined(COUNT_CUTS)
      ::left_out.InterlockedAdd(80u, cut ? 1u : 0u);  // recorder builds (rt_d3d12.hpp CUT_CLUSTERS_WORD)
      ::left_out.InterlockedAdd(84u, gone ? 1u : 0u);
#endif
      WriteCluster(cluster, ((cut && twin != NO_TWIN) ? twin : kind.w) + set_cluster, instance, set_cluster, clas_place, desc, block, kind, rest.y, first_vertex, vertices_address, first_triangle, corners, cut,
                   left_out || (gone && (sway_flags & SWAY_CUT) != 0u));
#if defined(BODIES)
      LinkBody(rest.zw, cluster, instance, set_cluster, left_out, !gone);
#endif
    }
    if (gone && thread.x < desc.w && (first_vertex >> CORNER_PIECE_SHIFT) < CORNER_STREAMED_PIECE) {
      // All at the cluster's own first corner: no triangle left, and the boxes stay small (OP-279, rt_scene_data.cs_6_5.hlsl). In the game's
      // pieces, which no shader writes, the mark alone takes it out: rt_sway runs behind every such request (rt_d3d12.hpp sway_flags).
      StoreEmpty(vertex, vertices_written.Load3((first_vertex & CORNER_IN_PIECE) * 16u));
    }
  }
  const uint garbage = garbage_count;
  if (garbage == 0u) return;  // so too of one with nothing left
  const uint repairs = room.x * RT_CLUSTER_ARGS_BYTES;
  // One without a good triangle needs no build.
  if (thread.x == 0u && garbage < desc.w) {
    uint place;
    ::left_out.InterlockedAdd(BAD_CLUSTERS, 1u, place);
    repair_place = place;
    if (place < room.y && from_template) {
      uint number;
      cluster_args.InterlockedAdd(repairs, 1u, number);
      repair_argument = number;
    }
  }
  GroupMemoryBarrierWithGroupSync();
  const uint place = repair_place;
  if (place >= room.y) {
    // Left out whole: its corners all in one place, one built from triangles its list too. Its own may be infinite, which empties the
    // whole structure.
    if (thread.x == 0u) {
      const uint2 zeros = draws[RT_DRAW_HEAD + 2u].xy;
      if (from_template) {
        cluster_args.Store2(arguments + 16u, zeros);
      } else {
        cluster_args.Store4(arguments + 24u, uint4(zeros, zeros));
      }
    }
    return;
  }
  const uint places = repairs + RT_REPAIR_COUNT_BYTES;
  const uint repair_arguments = places + room.y * RT_REPAIR_PLACE_BYTES;
  const uint list = repair_arguments + room.y * RT_REPAIR_ARGS_BYTES + place * RT_REPAIR_LIST_BYTES;
  const uint corner_copies = repair_arguments + room.y * (RT_REPAIR_ARGS_BYTES + RT_REPAIR_LIST_BYTES) + place * RT_REPAIR_CORNERS_BYTES;
  if (thread.x < desc.y) {
    // A corner no good triangle uses holds one that is: on this driver infinite corners empty the whole structure though no triangle
    // uses them, against DirectX-Specs Raytracing2.md:257 [OURS OP-325].
    uint from = thread.x;
    if ((corners_used[from / 32u] & (1u << (from % 32u))) == 0u) {
      uint first_word = 0u;
      while (first_word < 3u && corners_used[first_word] == 0u) ++first_word;
      from = first_word * 32u + firstbitlow(corners_used[first_word]);
    }
    cluster_args.Store4(corner_copies + thread.x * 16u, BuildCorner(first_vertex + from));
  }
  if (thread.x < RT_REPAIR_LIST_BYTES / 4u) {
    // Four bytes of the list, a word a thread: three bytes a thread would tear words.
    uint word = 0u;
    [unroll]
    for (uint part = 0u; part < 4u; ++part) {
      const uint index = thread.x * 4u + part;
      word |= ((staged_list[index / 3u] >> ((index % 3u) * 8u)) & 0xFFu) << (part * 8u);
    }
    cluster_args.Store(list + thread.x * 4u, word);
  }
  if (thread.x != 0u) return;
  const uint4 bases = draws[RT_DRAW_HEAD + 1u];
  const uint2 list_address = Address(bases.xy, list);
  const uint2 corners_address = Address(bases.xy, corner_copies);
  if (!from_template) {
    cluster_args.Store4(arguments + 24u, uint4(list_address, corners_address));
    return;
  }
  // Built once more behind the templates' call, at the same place: that one puts an empty cluster there first [OURS OP-326].
  const uint4 micromaps = draws[draw_row + RT_DRAW_MICROMAPS];
  // Not a cut man's: a micromap says "solid" before the cut is asked, so his twin template has none either.
  const bool with_micromaps = any(micromaps.xy != 0u) && !cut;
  const uint repair = repair_arguments + repair_argument * RT_REPAIR_ARGS_BYTES;
  const uint2 repaired_place = Address(bases.zw, repair_argument * room.z);
  cluster_args.Store4(repair, uint4(cluster, 0u, counts | (with_micromaps ? INDEX_FORMAT_32BIT << 28 : 0u), IdFlags(cluster, kind.x >> 16, cut)));
  cluster_args.Store4(repair + 16u, uint4(1u | (16u << 16), with_micromaps ? 4u << 16 : 0u, list_address));
  cluster_args.Store4(repair + 32u, uint4(corners_address, 0u, 0u));
  cluster_args.Store4(repair + 48u, with_micromaps ? uint4(micromaps.xy, Address(micromaps.zw, desc.z * 4u)) : 0u);
  cluster_args.Store2(places + repair_argument * RT_REPAIR_PLACE_BYTES, repaired_place);
  cluster_args.Store2(arguments + 16u, draws[RT_DRAW_HEAD + 2u].xy);
  cluster_args.Store2(room.x * 32u + cluster * 8u, repaired_place);
}
