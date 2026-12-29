/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The drop tool (recorder builds only: a harness's, never a player's; rt_d3d12.hpp SceneDrop, RENODX_TW_REF_DROP; R-2509, R-893
// (c)): the TLAS instance descs as rt_place wrote them, the chosen ones with BLAS address 0. Such an instance is inactive
// [NV / DXR: DirectX-Specs Raytracing.md "Inactive primitives and instances"; rt_place's own clear does the same] and gone from
// the tree; with mask 0 it would stay there and still cost every ray time. Into a list of its own: rt_place reads the last
// dispatch's list for the instances it keeps, so the placed ones stay those of a run without the tool.
// [NV: RTXPT takes instances out in one such pass between placing and build, one thread an instance, by the box against the view's
// sides and by the distance (Rtxpt/Shaders/TLASCull.hlsl:55-108, Sample.cpp:1876-1937), and never for its reference picture
// (Sample.cpp:1888-1891): so here only where a test asks for it. OURS, both for what the tool is for (what leaving them out saves,
// R-893 (c)): address 0 where RTXPT writes mask 0 (:88-90); `far` by the place where RTXPT takes the box's nearest point (:73-75),
// for a tree's trunk, leaves and swaying copy share their place and not their box, so a tree goes whole. `outside` goes by the box
// as RTXPT's, with Remix's test: also what lies past the far plane.]
// Modes: DROP_CLEAR (the counts, the table), DROP_TREES (with DROP_FAR: the places of the leaf meshes left out), DROP_WRITE,
// DROP_BOXES (with DROP_OUTSIDE, when the meshes changed: their boxes; rt_kept_boxes' are not in a recording).
// Build (build.ps1, recorder builds): dxc -T cs_6_5 -Fh rt_drop.h -Vn RT_DROP.

#include "./rt_kept_view.hlsli"

ByteAddressBuffer instances_placed : register(t0);     // D3D12_RAYTRACING_INSTANCE_DESC, 64 bytes each
ByteAddressBuffer record_triangles : register(t8);     // per record: its mesh's key (two words), its first triangle in position_pool, its triangles
ByteAddressBuffer position_pool : register(t18);       // rt_scene.hlsli's: the BLASes' corners, 36 bytes a triangle
RWByteAddressBuffer instances_written : register(u6);  // the TLAS's
RWStructuredBuffer<float4> build_rows : register(u7);  // three per record (rt_place)
// The counts (the instances with a BLAS before and after, then the left-out ones by kind: InstanceKind), then the table of the
// left-out leaf meshes' places (a key each, 0 empty), then the records' boxes in their BLAS's space (six floats each: the smallest
// corner, the largest; the smallest above the largest: no triangle).
RWByteAddressBuffer state : register(u8);

cbuffer Boxed : register(b0) {
  float4 box_low;  // xyz
  float4 box_high;
};

cbuffer Dispatch : register(b1) {
  uint mode;  // DROP_*
  uint instance_count;
  uint first_placed;  // the CPU's instances before the placed ones
  uint masks;         // an instance with one of these mask bits goes
  float far_metres;   // DROP_FAR's
  float outside_ndc;  // DROP_OUTSIDE's
  uint2 dispatch_padding;
};

cbuffer Camera : register(b2) {
  float4 view_projection[4];  // clip = (dot(position, [0]), ...)
  float4 camera;              // xyz
};

static const uint DROP_CLEAR = 0u;
static const uint DROP_TREES = 1u;
static const uint DROP_WRITE = 2u;
static const uint DROP_BOXES = 3u;
static const uint DROP_MODE = 15u;
static const uint DROP_BOX = 16u;
static const uint DROP_OUTSIDE = 32u;
static const uint DROP_FAR = 64u;
static const uint COUNT_BEFORE = 0u;
static const uint COUNT_AFTER = 4u;
static const uint COUNT_KINDS = 8u;
static const uint TABLE = 64u;
static const uint TABLE_ENTRIES = 1u << 20u;  // rt_d3d12.hpp SceneDrop::CLEARED_BYTES
static const uint BOXES = TABLE + TABLE_ENTRIES * 4u;
static const uint SOLID_INSTANCE = 0x01u;      // rt_place's instance masks
static const uint LEAF_INSTANCE = 0x04u;
static const uint CARD_INSTANCE = 0x80u;       // a far tree's cards
static const uint GRASS_INSTANCES = 0x38u;     // shown, swaying, still copies
static const uint HIDDEN_KIND = 8u;
static const uint INSTANCE_SOLIDS = 4u | 8u;  // rt_place's: solids are forced opaque, cloth forced not opaque

// Its mask's bit, or HIDDEN_KIND (mask 0: a swaying draw's still leaves).
uint InstanceKind(uint mask) {
  return (mask == 0u) ? HIDDEN_KIND : firstbitlow(mask);
}

// The place's key in 5 cm cells, as rt_place's ThingKey.
uint PlaceKey(int3 cell) {
  uint key = (asuint(cell.x) * 0x85EBCA77u) ^ 0x9E3779B1u;
  key = (key ^ asuint(cell.y)) * 0xC2B2AE3Du;
  key = (key ^ asuint(cell.z)) * 0x27D4EB2Fu;
  return (key ^ (key >> 15)) | 1u;
}

bool InTable(uint key) {
  uint slot = key & (TABLE_ENTRIES - 1u);
  [loop]
  for (uint probe = 0u; probe < 64u; ++probe) {
    const uint found = state.Load(TABLE + slot * 4u);
    if (found == key) return true;
    if (found == 0u) return false;
    slot = (slot + 1u) & (TABLE_ENTRIES - 1u);
  }
  return false;
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint index = id.x + id.y * (65535u * 64u);  // rows of 65535 groups (D3D12's most along x)
  if ((mode & DROP_MODE) == DROP_CLEAR) {
    if (index < (TABLE + TABLE_ENTRIES * 4u) / 16u) state.Store4(index * 16u, uint4(0u, 0u, 0u, 0u));
    return;
  }
  if ((mode & DROP_MODE) == DROP_BOXES) {
    const uint2 triangles = record_triangles.Load2(index * 16u + 8u);
    float3 low = 3.402823466e+38f;
    float3 high = -3.402823466e+38f;
    [loop]
    for (uint corner = 0u; corner < triangles.y * 3u; ++corner) {
      const float3 position = asfloat(position_pool.Load3(triangles.x * 36u + corner * 12u));
      if (!all(isfinite(position))) continue;
      low = min(low, position);
      high = max(high, position);
    }
    state.Store3(BOXES + index * 24u, asuint(low));
    state.Store3(BOXES + index * 24u + 12u, asuint(high));
    return;
  }
  if (index >= instance_count) return;
  const uint4 row0 = instances_placed.Load4(index * 64u);
  const uint4 row1 = instances_placed.Load4(index * 64u + 16u);
  const uint4 row2 = instances_placed.Load4(index * 64u + 32u);
  uint4 tail = instances_placed.Load4(index * 64u + 48u);
  const uint mask = tail.x >> 24;
  const bool active = (tail.z | tail.w) != 0u;
  const bool placed = active && index >= first_placed;
  bool dropped = active && (mask & masks) != 0u;
  if (placed) {
    // Its place: the build's origin where its rows put it (rt_place KeptInstance).
    const uint record = tail.x & 0xFFFFFFu;
    const float4 origin = float4(build_rows[record * 3u].w, build_rows[record * 3u + 1u].w, build_rows[record * 3u + 2u].w, 1.f);
    const float4 place = float4(dot(asfloat(row0), origin), dot(asfloat(row1), origin), dot(asfloat(row2), origin), 1.f);
    const bool leaves = (mask & (LEAF_INSTANCE | CARD_INSTANCE)) != 0u || (mask == 0u && ((tail.y >> 24) & INSTANCE_SOLIDS) == 0u);
    if ((mode & DROP_BOX) != 0u) dropped = dropped || (all(place.xyz >= box_low.xyz) && all(place.xyz <= box_high.xyz));
    if ((mode & DROP_OUTSIDE) != 0u) {
      // By its box, not its place: a wall whose place lies beside the view may still be seen.
      const float3 low = asfloat(state.Load3(BOXES + record * 24u));
      const float3 high = asfloat(state.Load3(BOXES + record * 24u + 12u));
      const float4 view[4] = {view_projection[0] / outside_ndc, view_projection[1] / outside_ndc, view_projection[2], view_projection[3]};
      dropped = dropped || (all(low <= high) && !BoxInView(low, high, asfloat(row0), asfloat(row1), asfloat(row2), view));
    }
    if ((mode & DROP_FAR) != 0u) {
      const bool far_off = distance(place.xyz, camera.xyz) > far_metres;
      if ((mode & DROP_MODE) == DROP_TREES) {
        if (!leaves || !far_off) return;
        const uint key = PlaceKey(int3(floor(place.xyz * 20.f)));
        uint slot = key & (TABLE_ENTRIES - 1u);
        [loop]
        for (uint probe = 0u; probe < 64u; ++probe) {
          uint previous = 0u;
          state.InterlockedCompareExchange(TABLE + slot * 4u, 0u, key, previous);
          if (previous == 0u || previous == key) return;
          slot = (slot + 1u) & (TABLE_ENTRIES - 1u);
        }
        return;
      }
      dropped = dropped || (far_off && (leaves || (mask & GRASS_INSTANCES) != 0u));
      // A tree's trunk: a solid within 2.5 cm of a left-out leaf mesh's place.
      if (!dropped && (mask & SOLID_INSTANCE) != 0u) {
        const int3 cell = int3(floor(place.xyz * 20.f - 0.5f));
        [loop]
        for (uint corner = 0u; corner < 8u && !dropped; ++corner) {
          dropped = InTable(PlaceKey(cell + int3(corner & 1u, (corner >> 1) & 1u, corner >> 2)));
        }
      }
    }
  }
  if ((mode & DROP_MODE) != DROP_WRITE) return;
  if (dropped) {
#if defined(MUTANT_DROP_MASK)
    tail.x &= 0xFFFFFFu;  // hidden, but still in the tree
#else
    tail.zw = 0u;
#endif
    state.InterlockedAdd(COUNT_KINDS + InstanceKind(mask) * 4u, 1u);
  }
  if (active) state.InterlockedAdd(COUNT_BEFORE, 1u);
  if ((tail.z | tail.w) != 0u) state.InterlockedAdd(COUNT_AFTER, 1u);
  instances_written.Store4(index * 64u, row0);
  instances_written.Store4(index * 64u + 16u, row1);
  instances_written.Store4(index * 64u + 32u, row2);
  instances_written.Store4(index * 64u + 48u, tail);
}
