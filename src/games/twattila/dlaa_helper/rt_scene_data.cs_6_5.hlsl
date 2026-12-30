/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray tracing's scene data (dlaa_helper/rt_d3d12.hpp), after the request's vertices reach D3D12: per
// captured triangle a still one's corners and a still leaf's UVs (rt_scene_data.hlsli), and each capture's record (the first
// triangle's thread): where its UVs and corners are, its opacity mask and flags, the alpha cut-off; a moving one's place of its
// corners. Captures without a place (first triangle ~0) are left out. As Tales of Arise's 0x7A1E0D19. Grass Ray Tracing Range: grass
// captured as drawn (every frame: Rome II's, WH1's, WH2's) goes empty past it, a triangle at its first vertex (placed
// and compact grass: rt_compact.cs_6_5.hlsl). What is left out of a structure updated in place becomes a point (CAPTURE_UPDATED),
// and what is left out of a cluster too, inside it (POINTS_PASS, a second dispatch).
// With RT_HIT_MATERIALS each capture that brings a surface its records' word and its instances' entries (rt_hit_materials.hlsli).
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_scene_data.h -Vn RT_SCENE_DATA, and with -D RT_HIT_MATERIALS -Fh rt_scene_data_materials.h
// -Vn RT_SCENE_DATA_MATERIALS.
#define SCENE_GROUP 64
#define SCENE_POSITIONS
#include "./rt_scene_data.hlsli"
#include "./rt_sway.hlsli"

#if defined(RT_HIT_MATERIALS)
#define HIT_MATERIALS_WRITTEN
#include "./rt_hit_materials.hlsli"
#include "./rt_compact_draws.h"

RWStructuredBuffer<HitEntry> entries_written : register(u0, space5);
RWStructuredBuffer<uint2> hit_words_written : register(u2, space5);
StructuredBuffer<HitSurface> hit_surfaces : register(t2, space5);
StructuredBuffer<uint4> hit_instance_values : register(t14, space5);  // four an instance
ByteAddressBuffer rows_streamed : register(t7);                        // the rows of what moves, 16 bytes a texel
static const uint NO_INSTANCE_VALUES = 0xFFFFFFFFu;                   // dlaa_bridge.h RT_NO_CORNERS
static const uint NO_ROWS = 0xFFFFFFFFu;                              // RT_NO_ROWS
#endif

static const uint CAPTURE_INSTANCED = 8u;  // dlaa_bridge.h RT_INSTANCED
static const uint CAPTURE_GRASS = 64u;     // RT_GRASS
static const uint CAPTURE_SUN_ONLY = 128u;  // RT_SUN_ONLY (sprite soldiers and far trees: RT_GRASS too)
// Not the bridge's (rt_d3d12.hpp sets it in the table): a capture whose structure is updated in place. An update may neither take
// a triangle out (NaN) nor bring one back (DXR, Raytracing.md "Inactive primitives and instances"), but a triangle that is a
// point is active and may become any other: a left-out one's three vertices go to one place.
static const uint CAPTURE_UPDATED = 0x80000000u;
static const uint CAPTURE_CLUSTER_TRIANGLES = 85u;  // dlaa_bridge.h RT_CAPTURE_CLUSTER_TRIANGLES

// Per capture, three each: first vertex, vertex count, its record's first triangle, UV offset (NO_UVS: it moves; with RECORD_ENTRY, which only
// what moves has, its first entry); record, its mask's id | flags << 16, its first
// triangle in `triangle_count` (captures need not start at a multiple of three vertices), its bridge flags; its alpha cut-off, then the
// triangles of each of its things << 16 (rt_cluster_places.hpp ThingTriangles; 0: it is not built from clusters) with RECORD_ENTRY's surface's
// number in hit_surfaces below them,
// its rows' first texel (rt_kept_boxes.cs_6_5.hlsl; what moves: RT_ROWS_IN_PIECE) and with RECORD_ENTRY its first instance's values
// (NO_INSTANCE_VALUES: none).
StructuredBuffer<uint4> capture_table : register(t8);

cbuffer Dispatch : register(b1) {
  uint capture_count;
  uint triangle_count;
  uint stage;         // 0, then POINTS_PASS where a capture is built from clusters
  float grass_range;  // Grass Ray Tracing Range (InViewRange; 0: any)
  float4 view_row3;   // the view-projection's row 3 (InViewRange)
};

cbuffer Camera : register(b2) {
  float3 camera;    // CAPTURE_UPDATED alone reads it
  uint own_corners;  // the helper's own piece of this scene (rt_corner_places.h), as a place's upper bits
};

// By their bits: a compiler may take a float for a number.
bool AnyNaN(uint3 bits) {
  return any((bits & 0x7FFFFFFFu) > 0x7F800000u);
}

// Whether the triangle whose corners start at vertex `first` is one of the game's, and its first corner's bits.
bool TriangleStands(uint first, float longest_edge, out uint3 corner) {
  corner = BuildCorner(first).xyz;
  if (GarbageCorner(asfloat(corner))) return false;
  return !GarbageTriangle(asfloat(corner), asfloat(BuildCorner(first + 1u).xyz), asfloat(BuildCorner(first + 2u).xyz), longest_edge);
}

// The second dispatch (`stage`), behind a barrier for the vertices. A cluster built from triangles with a NaN in it can lose others that stand
// (R-2939: 17 of 29,166 rays), so what is left out of one is a point [NV: vk_tessellated_clusters 6cebbf7
// README.md:335-339, tessellation_combined.glsl:33-37: collapsed onto a corner of the same cluster, never hit, the others stay;
// DirectX-Specs Raytracing2.md:261, two equal positions]. On a corner of a triangle that stands the cluster's box stays as it was: its own
// first corner (cut, or past the range: the first dispatch), for garbage and what came empty that of the cluster's first that stands (this
// one). The camera's place would draw the cluster out to the camera, for every ray between. A cluster without one that stands stays empty
// (NaN): it has nothing to lose.
// Two dispatches: a cluster's triangles lie in several groups, and no order holds between groups. Garbage read while another group moved it
// to its point was a mix of both that could pass for a triangle that stands, so the place changed from run to run. Empty (three NaNs) first,
// every mix of NaN and the point has a NaN or is the point.
static const uint POINTS_PASS = 1u;

[numthreads(SCENE_GROUP, 1, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 thread : SV_GroupThreadID) {
  // Rows of 65535 groups (D3D12's most along x).
  const uint triangle_index = id.y * 65535u * SCENE_GROUP + id.x;
  // A second row's groups past the count, nearly a row of them: the whole group at once, by its first triangle (a thread
  // may not leave alone before the group's barrier).
  if (triangle_index - thread.x >= triangle_count) return;
  staged_slots[thread.x] = NO_SLOT;
  uint3 vertex = 0u;
  bool left_out_triangle = false;
  uint3 left_out_at = INACTIVE;
  if (triangle_index < triangle_count) {
    uint low = 0u;
    uint high = capture_count - 1u;
    while (low < high) {
      const uint middle = (low + high + 1u) / 2u;
      if (capture_table[middle * 3u + 1u].z <= triangle_index) {
        low = middle;
      } else {
        high = middle - 1u;
      }
    }
    const uint4 capture = capture_table[low * 3u];
    const uint4 placement = capture_table[low * 3u + 1u];
    const uint local = triangle_index - placement.z;
    const bool placed = capture.z != 0xFFFFFFFFu && local * 3u < capture.y;
    const uint thing_triangles = capture_table[low * 3u + 2u].y >> 16;
    const float longest_edge = ((placement.w & CAPTURE_TERRAIN) == 0u) ? MAX_PART : MAX_EDGE;
    [branch] if (stage == POINTS_PASS) {
      vertex = capture.x + local * 3u + uint3(0u, 1u, 2u);
      if (placed && thing_triangles != 0u && AnyNaN(vertices_written.Load3(vertex.x * 16u))) {
        // Its cluster as rt_cluster_places.hpp CapturedClusterTriangles cuts it: counted from its thing's first triangle, not past its end.
        const uint in_thing = local % thing_triangles;
        const uint before = in_thing % CAPTURE_CLUSTER_TRIANGLES;
        const uint first = local - before;
        const uint triangles = min(CAPTURE_CLUSTER_TRIANGLES, min(thing_triangles - (in_thing - before), (capture.y / 3u) - first));
        [loop]
        for (uint other = 0u; other < triangles && !left_out_triangle; ++other) {
          left_out_triangle = TriangleStands(capture.x + ((first + other) * 3u), longest_edge, left_out_at);
        }
      }
    } else if (placed) {
      const bool masked = ((placement.y >> 16) & RECORD_MASKED) != 0u;
      const bool has_entry = ((placement.y >> 16) & RECORD_ENTRY) != 0u;
      const uint uvs = has_entry ? NO_UVS : capture.w;
      const bool updated = (placement.w & CAPTURE_UPDATED) != 0u;
      vertex = capture.x + local * 3u + uint3(0u, 1u, 2u);
      // [OURS OP-279: DXR leaves the place to us; NVIDIA: not all at the origin, which spoils the boxes (developer.nvidia.com/blog/
      // creating-optimal-meshes-for-ray-tracing, "Be careful with degenerate triangles").] Garbage's is the camera's: no ray hits a point, and
      // it is within the structure's box or near it.
      // Garbage at its own vertex could lie 200 km out and spread the box, which this pass is there to prevent.
      if (updated) {
        left_out_at = asuint(camera);
      }
      // A static capture stays as captured while the camera moves: only those captured every frame.
      if ((placement.w & (CAPTURE_DYNAMIC | CAPTURE_GRASS | CAPTURE_SUN_ONLY | CAPTURE_INSTANCED)) == (CAPTURE_DYNAMIC | CAPTURE_GRASS)
          && !InViewRange(asfloat(BuildCorner(vertex.x).xyz), view_row3, grass_range)) {
        left_out_triangle = true;
        // Past the range: where it stands, unless that is garbage too.
        const uint3 first = BuildCorner(vertex.x).xyz;
        if (updated && !AnyNaN(first) && !any(abs(asfloat(first)) > MAX_COORDINATE)) {
          left_out_at = first;
        }
      } else {
        float3 fourth;
        left_out_triangle = WriteTriangle(thread.x, vertex, (placement.w & (CAPTURE_DYNAMIC | CAPTURE_TERRAIN | CAPTURE_WATER)) == CAPTURE_DYNAMIC, low,
                                          ((placement.w & CAPTURE_DYNAMIC) == 0u) ? capture.z + local : NO_SLOT,
                                          (uvs != NO_UVS) ? uvs + local * 3u : NO_UVS, fourth);
        // What the game cuts off a soldier: left out as DXR has it (in a BLAS: Raytracing.md "Inactive primitives and instances"; in a cluster:
        // POINTS_PASS).
        if (!left_out_triangle && Severs(placement.w, masked) && NothingLeft(CutCorners(fourth, masked), masked)) {
          left_out_triangle = true;
          // Cut off, not garbage: a point on its own first corner, so his box stays his [NV: vk_tessellated_clusters 6cebbf7 README.md:335-339,
          // tessellation_combined.glsl:33-37].
          if (updated) left_out_at = vertices_written.Load3(vertex.x * 16u);
        }
        // A puff's square (rt_smoke's CORNERS: its middle halves the side its two triangles share) as large as its disc gives
        // shade (SmokeReach); its corners keep their UVs. A card with the game's picture stays whole.
        if (((placement.y >> 16) & RECORD_SMOKE) != 0u && ((placement.y >> 16) & RECORD_SMOKE_CARDS) == 0u && !left_out_triangle) {
          const float3 middle = 0.5f * (asfloat(BuildCorner(vertex.x).xyz) + asfloat(BuildCorner(((local & 1u) == 0u) ? vertex.z : vertex.y).xyz));
          const float reach = SmokeReach(abs(UnpackUv(BuildCorner(vertex.x).w)).x - 1.f);
          [unroll]
          for (uint corner = 0u; corner < 3u; ++corner) {
            const uint place = (vertex[corner] & CORNER_IN_PIECE) * 16u;
            vertices_written.Store3(place, asuint(lerp(middle, asfloat(vertices_written.Load3(place)), reach)));
          }
        }
      }
      // In a cluster: on its own first corner, or empty until POINTS_PASS.
      if (left_out_triangle && thing_triangles != 0u && !TriangleStands(vertex.x, longest_edge, left_out_at)) {
        left_out_at = INACTIVE;
      }
      if (local == 0u) {
        records_written[placement.x] = uint4(uvs, capture.z, placement.y,
                                             masked ? capture_table[low * 3u + 2u].x : (Severs(placement.w, false) ? RECORD_SEVERED : 0u));
        if ((placement.w & CAPTURE_DYNAMIC) != 0u) {
          position_pool_written.Store2(CORNER_PLACES_OFFSET + placement.x * 8u, uint2(own_corners + capture.x, CORNERS_IN_ORDER));
        }
      }
#if defined(RT_HIT_MATERIALS)
      [branch] if (has_entry) {
        const uint3 drawn = capture_table[low * 3u + 2u].yzw;
        const uint surface = drawn.x & 0xFFFFu;
        const uint corners = hit_surfaces[surface].instance_corners;
        if (local == 0u) hit_words_written[placement.x] = uint2(surface, capture.w);
        // An instance's first triangle's thread writes its entry; a rigid one's rows are four texels. A rope's strips: four of theirs are two of
        // the drawn ribbon's, which the surface counts.
        const bool strips = ((placement.y >> 16) & (RECORD_MASKED | RECORD_STRIPS)) == RECORD_STRIPS;
        const uint drawn_corner = strips ? (local >> 1) * 3u : local * 3u;
        if (drawn_corner % corners == 0u && (!strips || (local & 1u) == 0u)) {
          const uint instance = drawn_corner / corners;
          HitEntry entry = (HitEntry)0;
          entry.surface = surface;
          if (drawn.z != NO_INSTANCE_VALUES) {
            uint i;
            for (i = 0u; i < 4u; ++i) entry.instance[i] = hit_instance_values[(drawn.z + instance) * 4u + i];
            // A draw may have a rigid surface and no rows (a see-through layer's: its corners stand already). NO_ROWS has RT_ROWS_IN_PIECE's bit too, and
            // as a place it lies 4 GB behind the buffer: a root view has no bounds, the read stopped the card.
            [branch] if (hit_surfaces[surface].layout == MATERIAL_LAYOUT_RIGID && drawn.y != NO_ROWS) {
              const uint rows = ((drawn.y & ~RT_ROWS_IN_PIECE) + (instance * 4u)) * 16u;
              if ((drawn.y & RT_ROWS_IN_PIECE) != 0u) {
                for (i = 0u; i < 3u; ++i) entry.rows[i] = asfloat(vertices_written.Load4(rows + (i * 16u)));
              } else {
                for (i = 0u; i < 3u; ++i) entry.rows[i] = asfloat(rows_streamed.Load4(rows + (i * 16u)));
              }
            }
          }
          entries_written[capture.w + instance] = entry;
        }
      }
#endif
    }
  }
  AllMemoryBarrierWithGroupSync();  // the staged words and the vertices (StoreEmpty)
  if (left_out_triangle) {
    StoreEmpty(vertex, left_out_at);
  }
  StorePositions(thread.x);
}
