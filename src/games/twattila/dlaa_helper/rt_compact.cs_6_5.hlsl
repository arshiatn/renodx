/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray tracing's compact draws (bridge v16, dlaa_helper/rt_d3d12.hpp): the addon streamed each draw's
// vertices once, in its cluster set's order (a block per instance). A group per cluster of a draw's instance: its first
// thread writes the cluster's arguments (RTX Mega Geometry; geometry index: the cluster's), its record and the place of its
// corners (rt_corner_places.h), a thread per triangle its normal and a leaf's UVs (rt_scene_data.hlsli). The first
// `templated_clusters` clusters (draws' whose set has templates) are instantiated from their template with their vertices in the vertex buffer (32 bytes of
// arguments each), at places of their own (8 bytes each, behind all the arguments that run has room for: its draw's address and its
// set's blocks and offsets, R-2514); the others are built from their triangles' 8-bit indices in the set's pool (64 bytes each, after
// `built_arguments` bytes). A swaying placed draw's instance SwayTraced turns down (rt_sway.hlsli), grass's past
// InViewRange, or a unit's (RT_UNIT, no rows: its block's first vertex) past Units Ray Tracing Range: its clusters'
// arguments marked in their last word (rt_sway.cs_6_5.hlsl leaves them out), its triangles not written (but its first
// instance's: the set's micromap bake reads those UVs). SCENE_DROP (recorder builds' drop tool, rt_drop.cs_6_5.hlsl's far): the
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
// its block's vertices, its set's triangles, its normals' and UVs' offsets (NO_UVS: not alpha-tested); its record's mask's
// id | flags << 16, its index for the garbage count, its bridge flags, its set's first template; a swaying placed
// draw's instances' rows (four texels each; NO_ROWS: none), its alpha cut-off, with BODIES its first instance's record of the
// add-on's (BODY_NONE: none) and its set's number; RT_DRAW_PLACE; behind them all RT_DRAW_HEAD.
StructuredBuffer<uint4> draws : register(t8);
// Each template's cluster's first block in an instance of its set. In rt_scene.hlsli's position_pool's slot, which this pass writes
// (u0, space1) and never reads.
ByteAddressBuffer template_offsets : register(t18);
// rt_cluster_places.hpp ArgumentsLayout: NVAPI's INSTANTIATE_TEMPLATE_ARGS (32 bytes each), their places, then from `built_arguments` its
// TRIANGLE_CLUSTER_ARGS (64 bytes each).
RWByteAddressBuffer cluster_args : register(u8);

cbuffer Dispatch : register(b1) {
  uint draw_count;
  uint cluster_count;
  uint first_record;  // the units' instance's InstanceID (a cluster's record: its geometry index past it)
  uint body_list;  // BODIES: which of body_map's lists by record is this frame's
  uint2 vertices_address;  // GPU addresses (low, high): the vertex buffer's, the pool's
  uint2 sets_address;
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
// A left-out triangle's vertices in a unit's block inside Units Ray Tracing Range: another NaN, so a group that reads the
// block's first vertex after another emptied it still learns the block's answer. [OURS OP-278: no official form; the answer
// travels in the vertex, no pass or buffer before this one.]
static const uint3 INACTIVE_IN_RANGE = 0x7FC00001u;
static const uint INDEX_FORMAT_8BIT = 1u;  // NVAPI's cluster index format
static const uint GEOMETRY_NO_DUPLICATE_ANYHIT = 1u << 30;  // and geometry flags
static const uint GEOMETRY_OPAQUE = 1u << 31;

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
  // Its instance's origin (its rows' translation, as rt_place reads it).
  bool left_out = false;
  uint3 emptied = INACTIVE;
  if ((sway_flags & SWAY_CUT) != 0u && rows != NO_ROWS) {
    const uint row = (rows + (instance * 4u)) * 16u;
    const float3 origin = asfloat(uint3(vertices_written.Load(row + 12u), vertices_written.Load(row + 28u), vertices_written.Load(row + 44u)));
    left_out = !SwayTraced(origin, sway_view[0], sway_view[1], sway_view[2], sway_range, sway_flags)
               || ((kind.z & DRAW_GRASS) != 0u && !InViewRange(origin, sway_view[2], grass_range));
  } else if ((sway_flags & SWAY_CUT) != 0u && (sway_flags >> 16) != 0u && (kind.z & DRAW_UNIT) != 0u) {
    // Any of the three: the load can meet the store half way. Both as integers: a compiler may take a float as never NaN.
    const uint3 place = vertices_written.Load3((draw.y + instance * block.x) * 16u);
    left_out = !any(place == INACTIVE_IN_RANGE)
               && (any(place == INACTIVE) || !InViewRange(asfloat(place), sway_view[2], f16tof32(sway_flags >> 16)));
    emptied = left_out ? INACTIVE : INACTIVE_IN_RANGE;
  }
#if defined(SCENE_DROP)
  if (rows != NO_ROWS) {
    const uint row = (rows + (instance * 4u)) * 16u;
    const float3 place = asfloat(uint3(vertices_written.Load(row + 12u), vertices_written.Load(row + 28u), vertices_written.Load(row + 44u)));
    left_out = left_out || distance(place, drop_camera) > drop_far;
  }
#endif
  const uint4 desc = sets.Load4(draw.z + (local - instance * draw.w) * 16u);
  const uint first_vertex = draw.y + instance * block.x + desc.x;
  const uint first_triangle = instance * block.y + desc.z;  // of the draw's
  const uint corners = draw.z + draw.w * 16u + desc.z * 3u;
  const bool masked = ((kind.x >> 16) & RECORD_MASKED) != 0u;
  const bool asked = ((kind.x >> 16) & (RECORD_MASKED | RECORD_THIN)) != 0u;  // rt_d3d12.hpp RECORDS_ASKED
  if (thread.x == 0u) {
    if (cluster < templated_clusters) {
      // Its cluster id and geometry index past the template's (0), the template, its vertices (16-byte stride).
      const uint arguments = cluster * 32u;
      cluster_args.Store4(arguments, uint4(cluster, cluster, Address(templates_address, (kind.w + local - instance * draw.w) * template_bytes)));
      cluster_args.Store4(arguments + 16u, uint4(Address(vertices_address, first_vertex * 16u), 16u, left_out ? 1u : 0u));
      const uint3 place = draws[draw_row + RT_DRAW_PLACE].xyz;
      const uint instance_blocks = instance * place.z;
      const uint blocks = instance_blocks + template_offsets.Load((kind.w + local - instance * draw.w) * 4u);
      uint2 address = Address(place.xy, blocks << 7u);
      address.y += blocks >> 25u;
      cluster_args.Store2(draws[RT_DRAW_HEAD].x * 32u + cluster * 8u, address);
    } else {
      const uint arguments = built_arguments + (cluster - templated_clusters) * 64u;
      cluster_args.Store4(arguments, uint4(cluster, 0u, desc.w | (desc.y << 9) | (INDEX_FORMAT_8BIT << 24),
                                           cluster | (asked ? GEOMETRY_NO_DUPLICATE_ANYHIT : GEOMETRY_OPAQUE)));
      cluster_args.Store4(arguments + 16u, uint4(1u | (16u << 16), 0u, Address(sets_address, corners)));
      cluster_args.Store4(arguments + 32u, uint4(Address(vertices_address, first_vertex * 16u), 0u, 0u));
      cluster_args.Store4(arguments + 48u, uint4(0u, 0u, 0u, left_out ? 1u : 0u));
    }
    records_written[first_record + cluster] = uint4(masked ? block.w + first_triangle * 3u : NO_UVS, block.z + first_triangle, kind.x,
                                                    masked ? rows_cutoff.y : 0u);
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
  const bool written = !left_out || instance == 0u;
  // The whole group's at once, before its barrier: by its rows, which this pass never writes. A unit's is by its block's first
  // vertex, which another group may be emptying (StoreEmpty): a thread's own load, so its threads go on.
  if (rows != NO_ROWS && !written) return;
  uint3 vertex = 0u;
  bool left_out_triangle = false;
  if (written && thread.x < desc.w) {
    // Its three bytes, from the two words around them.
    const uint address = corners + thread.x * 3u;
    const uint2 words = sets.Load2(address & ~3u);
    const uint shift = (address & 3u) * 8u;
    const uint packed = (shift == 0u) ? words.x : ((words.x >> shift) | (words.y << (32u - shift)));
    const uint triangle_index = first_triangle + thread.x;
    vertex = first_vertex + uint3(packed & 0xFFu, (packed >> 8) & 0xFFu, (packed >> 16) & 0xFFu);
    left_out_triangle = WriteTriangle(thread.x, vertex, (kind.z & CAPTURE_TERRAIN) == 0u, kind.y, block.z + triangle_index,
                                      masked ? block.w + triangle_index * 3u : NO_UVS, false);
  }
  AllMemoryBarrierWithGroupSync();  // the vertices (StoreEmpty)
  if (left_out_triangle) {
    StoreEmpty(vertex, emptied);
  }
}
