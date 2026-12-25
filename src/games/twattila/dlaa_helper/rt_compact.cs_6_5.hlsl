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
// instance's: the set's micromap bake reads those UVs).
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
  float grass_range;        // Grass Ray Tracing Range (rt_sway.hlsli InViewRange; 0: any)
  float4 sway_view[3];  // the view-projection's rows 0, 1 and 3
};

#if defined(SCENE_DROP)
cbuffer Drop : register(b0) {
  float3 drop_camera;
  float drop_far;
};
#endif

static const uint NO_ROWS = 0xFFFFFFFFu;
static const uint DRAW_GRASS = 64u;  // dlaa_bridge.h RT_GRASS, in a draw's bridge flags
static const uint DRAW_UNIT = 2048u;  // RT_UNIT
static const uint INDEX_FORMAT_8BIT = 1u;  // NVAPI's cluster index formats
static const uint INDEX_FORMAT_32BIT = 4u;
static const uint GEOMETRY_NO_DUPLICATE_ANYHIT = 1u << 30;  // and geometry flags
static const uint GEOMETRY_OPAQUE = 1u << 31;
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

// Where an instance stands: its rows' translation, as rt_place reads it.
float3 PlacedAt(uint rows, uint instance) {
  const uint row = ((rows & ~RT_ROWS_IN_PIECE) + (instance * 4u)) * 16u;
  if ((rows & RT_ROWS_IN_PIECE) != 0u) return asfloat(uint3(vertices_written.Load(row + 12u), vertices_written.Load(row + 28u), vertices_written.Load(row + 44u)));
  return asfloat(uint3(rows_streamed.Load(row + 12u), rows_streamed.Load(row + 28u), rows_streamed.Load(row + 44u)));
}

// `bytes` past the GPU address `base`.
uint2 Address(uint2 base, uint bytes) {
  const uint low = base.x + bytes;
  return uint2(low, base.y + ((low < base.x) ? 1u : 0u));
}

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
  const uint2 rows_cutoff = draws[draw_row + 3u].xy;
  const uint rows = rows_cutoff.x;
  const uint local = cluster - draw.x;
  const uint instance = local / draw.w;
  bool left_out = false;
  if ((sway_flags & SWAY_CUT) != 0u && rows != NO_ROWS) {
    const float3 origin = PlacedAt(rows, instance);
    left_out = !SwayTraced(origin, sway_view[0], sway_view[1], sway_view[2], sway_range, sway_flags)
               || ((kind.z & DRAW_GRASS) != 0u && !InViewRange(origin, sway_view[2], grass_range));
  } else if ((sway_flags & SWAY_CUT) != 0u && (sway_flags >> 16) != 0u && (kind.z & DRAW_UNIT) != 0u) {
    // A garbage corner says nothing about where he stands: he stays in, or one torn corner would take the whole soldier.
    const uint3 place = BuildCorner(draw.y + instance * block.x).xyz;
    left_out = !GarbageCorner(asfloat(place)) && !InViewRange(asfloat(place), sway_view[2], f16tof32(sway_flags >> 16));
  }
#if defined(SCENE_DROP)
  if (rows != NO_ROWS) left_out = left_out || distance(PlacedAt(rows, instance), drop_camera) > drop_far;
#endif
  const uint4 desc = sets.Load4(draw.z + (local - instance * draw.w) * 16u);
  const uint first_vertex = draw.y + instance * block.x + desc.x;
  const uint2 vertices_address = Address(draws[draw_row + RT_DRAW_BLOCK].xy, (instance * block.x + desc.x) * 16u);
  const uint first_triangle = instance * block.y + desc.z;  // of the draw's
  const uint corners = draw.z + draw.w * 16u + desc.z * 3u;
  const bool masked = ((kind.x >> 16) & RECORD_MASKED) != 0u;
  const uint id_flags = cluster | (((kind.x >> 16) & (RECORD_MASKED | RECORD_THIN)) != 0u ? GEOMETRY_NO_DUPLICATE_ANYHIT : GEOMETRY_OPAQUE);  // rt_d3d12.hpp RECORDS_ASKED
  const uint counts = desc.w | (desc.y << 9) | (INDEX_FORMAT_8BIT << 24);
  const uint4 room = draws[RT_DRAW_HEAD];
  const bool from_template = cluster < templated_clusters;
  const uint arguments = from_template ? cluster * 32u : built_arguments + (cluster - templated_clusters) * 64u;
  const uint own_place = room.x * 32u + cluster * 8u;  // one from templates
  if (thread.x == 0u) {
    if (from_template) {
      // Its cluster id and geometry index past the template's (0), the template, its vertices (16-byte stride).
      cluster_args.Store4(arguments, uint4(cluster, cluster, Address(templates_address, (kind.w + local - instance * draw.w) * template_bytes)));
      cluster_args.Store4(arguments + 16u, uint4(vertices_address, 16u, left_out ? 1u : 0u));
      const uint3 place = draws[draw_row + RT_DRAW_PLACE].xyz;
      const uint instance_blocks = instance * place.z;
      const uint blocks = instance_blocks + template_offsets.Load((kind.w + local - instance * draw.w) * 4u);
      uint2 address = Address(place.xy, blocks << 7u);
      address.y += blocks >> 25u;
      cluster_args.Store2(own_place, address);
    } else {
      cluster_args.Store4(arguments, uint4(cluster, 0u, counts, id_flags));
      cluster_args.Store4(arguments + 16u, uint4(1u | (16u << 16), 0u, Address(sets_address, corners)));
      cluster_args.Store4(arguments + 32u, uint4(vertices_address, 0u, 0u));
      cluster_args.Store4(arguments + 48u, uint4(0u, 0u, 0u, left_out ? 1u : 0u));
    }
    records_written[first_record + cluster] = uint4(NO_UVS, block.z + first_triangle, kind.x, masked ? rows_cutoff.y : 0u);
#if defined(MUTANT_PLACE_OF_SET)
    position_pool_written.Store2(CORNER_PLACES_OFFSET + (first_record + cluster) * 8u, uint2(first_vertex, corners - desc.z * 3u));  // tests only
#else
    position_pool_written.Store2(CORNER_PLACES_OFFSET + (first_record + cluster) * 8u, uint2(first_vertex, corners));
#endif
#if defined(BODIES)
    // His cluster with this number last frame, where he was in the rays with the same set. One left out is in no list and has no
    // past: a light kept on him then would be lit where nothing stands.
    const uint2 body = draws[draw_row + 3u].zw;
    if (body.x != BODY_NONE) {
      const uint number = BODY_CLUSTER | cluster;
      const uint record = body.x + instance;
      const uint in_set = local - instance * draw.w;
      body_map_out.Store(BodyPairAt(number) + 4u, BODY_NONE);
      if (!left_out && record < BODY_SOLDIER_ROOM) {
        if (in_set == 0u) {
          body_map_out.Store2(BodySoldierAt(body_list, record), uint2(number, body.y));
        }
        const uint past = BodyAnswer(0u, record);
        if (past != 0u && past <= BODY_SOLDIER_ROOM) {
          const uint2 there = body_map_out.Load2(BodySoldierAt(1u - body_list, past - 1u));
          if (there.x != BODY_NONE && there.y == body.y) BodyLink(there.x + in_set, number);
        }
      }
    }
#endif
  }
  // The whole group at once, before its barrier: by what this pass never writes.
  if (left_out && instance != 0u) return;
  staged_list[thread.x] = 0u;
  if (thread.x < desc.w) {
    // Its three bytes, from the two words around them.
    const uint address = corners + thread.x * 3u;
    const uint2 words = sets.Load2(address & ~3u);
    const uint shift = (address & 3u) * 8u;
    const uint packed = (shift == 0u) ? words.x : ((words.x >> shift) | (words.y << (32u - shift)));
    const uint3 own = uint3(packed & 0xFFu, (packed >> 8) & 0xFFu, (packed >> 16) & 0xFFu);
    if (WriteTriangle(thread.x, first_vertex + own, (kind.z & CAPTURE_TERRAIN) == 0u, kind.y, NO_SLOT,
                      (instance == 0u && block.w != NO_UVS) ? block.w + (first_triangle + thread.x) * 3u : NO_UVS)) {
      InterlockedAdd(garbage_count, 1u);
      staged_list[thread.x] = own.x * 0x010101u;
    } else {
      [unroll]
      for (uint corner = 0u; corner < 3u; ++corner) InterlockedOr(corners_used[own[corner] / 32u], 1u << (own[corner] % 32u));
      staged_list[thread.x] = packed & 0xFFFFFFu;
    }
  }
  GroupMemoryBarrierWithGroupSync();  // the list
  const uint garbage = garbage_count;
  if (garbage == 0u) return;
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
  const bool with_micromaps = any(micromaps.xy != 0u);
  const uint repair = repair_arguments + repair_argument * RT_REPAIR_ARGS_BYTES;
  const uint2 repaired_place = Address(bases.zw, repair_argument * room.z);
  cluster_args.Store4(repair, uint4(cluster, 0u, counts | (with_micromaps ? INDEX_FORMAT_32BIT << 28 : 0u), id_flags));
  cluster_args.Store4(repair + 16u, uint4(1u | (16u << 16), with_micromaps ? 4u << 16 : 0u, list_address));
  cluster_args.Store4(repair + 32u, uint4(corners_address, 0u, 0u));
  cluster_args.Store4(repair + 48u, with_micromaps ? uint4(micromaps.xy, Address(micromaps.zw, desc.z * 4u)) : 0u);
  cluster_args.Store2(places + repair_argument * RT_REPAIR_PLACE_BYTES, repaired_place);
  cluster_args.Store2(arguments + 16u, draws[RT_DRAW_HEAD + 2u].xy);
  cluster_args.Store2(own_place, repaired_place);
}
