/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray tracing's scene data passes (dlaa_helper/rt_d3d12.hpp): rt_scene_data.cs_6_5.hlsl for the captures,
// rt_compact.cs_6_5.hlsl for the compact draws (bridge v16). Per triangle a still one's corners into the position pool and a still leaf's
// three UVs (the vertex texture's w: two halves) into the UV pool, a moving leaf's UVs only for a micromap bake (the rays take what moves
// from its vertices: rt_scene.hlsli TriangleCorners, TriangleUvs). Garbage triangles (rt_scene.hlsli GarbageTriangle) are left out
// of the structures and counted with the first capture or draw that had one: a corner that is no number or past MAX_COORDINATE, or an
// edge past a part's size (MAX_PART: a unit's, grass's or cloth's) or MAX_EDGE (the ground's; the water's, whose river plane has edges of
// 684 to 778 m in the recorded frames, its sea up to 2,989). A vertex millions of metres out spread the scene's
// bounds until every ray met every instance (traces of a second, GPU resets, ATN 2026-10-28).
// A pass defines SCENE_GROUP, its group's threads, before this file; each thread with a triangle calls WriteTriangle. The captures' then
// empties a garbage triangle's vertices behind the group's barrier (NaN: StoreEmpty), the compact draws' leaves them and gives the
// cluster a list without it. One that also writes still meshes' corners defines SCENE_POSITIONS: every thread of a group that writes
// stages its slot first (NO_SLOT without a triangle) and ends with StorePositions.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SCENE_DATA_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SCENE_DATA_HLSLI_

#include "./rt_scene.hlsli"

// The helper's own piece, bound to be written in these passes: the scene's vertices that no piece of the game's holds, 16 bytes each (w: a leaf
// vertex's UV as two halves).
RWByteAddressBuffer vertices_written : register(u6);
// Triangles left out: far off, stretched parts, stretched others; an example's source (the first thread to claim it) and
// its three vertices; those with a corner that is no number, rt_compact's clusters with a garbage triangle, two words unused, the
// clusters a soldier's cut meets and those it leaves nothing of (rt_compact with COUNT_CUTS) (rt_d3d12.hpp LEFT_OUT_BYTES).
RWByteAddressBuffer left_out : register(u7);
RWBuffer<uint4> records_written : register(u3);
RWBuffer<uint> uv_pool_written : register(u4);
// rt_scene.hlsli's position_pool, written here (ROOT_SCRATCH, bound for these two passes alone): still meshes' corners, moving
// records' places (rt_corner_places.h).
RWByteAddressBuffer position_pool_written : register(u0, space1);

static const uint CAPTURE_TERRAIN = 1u;  // dlaa_bridge.h RT_TERRAIN
static const uint CAPTURE_DYNAMIC = 2u;  // RT_DYNAMIC
static const uint CAPTURE_FOLIAGE = 4u;  // RT_FOLIAGE
static const uint CAPTURE_WATER = 131072u;  // RT_WATER
static const uint CAPTURE_SEVERED = 1048576u;  // RT_SEVERED: the corners' fourth numbers say what the game cuts off (CutCorners)
static const float MAX_EDGE = 5000.f;  // what is no part's (rt_scene.hlsli MAX_PART) [OURS OP-280]
static const uint NO_UVS = 0xFFFFFFFFu;
static const uint NO_SLOT = 0xFFFFFFFFu;

#if defined(SCENE_POSITIONS)
// R-2364: the group's positions on their way to position_pool_written, nine words a thread, and each thread's slot there
// (NO_SLOT: none). A thread's own three 12-byte stores lie 36 bytes from the next thread's, so each touched
// ~32 cache sectors a little (Nsight: L2 20 -> 80 % busy in rt_compact). Through here a wave stores one contiguous run of
// words: the CUDA C++ Best Practices Guide's shared memory to coalesce global accesses (10.2.1, 10.2.3.3), as RTXPT 1.9.0
// stages its loads and stores (GPUSort/FFX_ParallelSort.h:282-341). [OURS] A thread's words together (stride 9), not that
// file's [word][thread]: the words go out in the pool's order, and an odd stride spreads 32 threads' words over 32 banks
// (CUDA C++ Programming Guide 2.3.4.2). [OURS] Inside the passes that read the vertices, not a thread a vertex as skinning
// writes positions (Falcor Scene/Animation/Skinning.slang:143-150): the test for garbage needs a triangle's three at once.
groupshared uint staged_positions[SCENE_GROUP * 9];
groupshared uint staged_slots[SCENE_GROUP];
#endif

// SceneCorner for these passes: the helper's own piece is no shader resource while it is written.
uint4 BuildCorner(uint place) {
  const uint piece = place >> CORNER_PIECE_SHIFT;
  // The see-through layers' piece has the last number, for the second one is the moving bodies'; this pass writes it too, as the helper's own.
  if (piece >= CORNER_STREAMED_PIECE && piece != CORNER_LAYERS_PIECE) return SceneCorner(place);
  return vertices_written.Load4((place & CORNER_IN_PIECE) * 16u);
}

static const uint3 INACTIVE = 0x7FC00000u;  // a left-out triangle's vertices: out of the structure (NaN)

// Whether the fourth numbers of a draw's corners hold a cut (`flags`: dlaa_bridge.h's; the add-on says so a draw [NV: RTX Remix a437ee8
// rtx_instance_manager.cpp:1032]). An alpha-tested part counted as solid (no room for its UVs) has its UV there, not the cut.
bool Severs(uint flags, bool masked) {
  return (flags & CAPTURE_SEVERED) != 0u && ((flags & CAPTURE_FOLIAGE) != 0u) == masked;
}

// Which corners of such a draw's triangle are cut, by their fourth numbers (rt_capture.hlsli RtSevered).
bool3 CutCorners(float3 fourth, bool masked) {
  return masked ? (asuint(fourth) == RT_SEVERED_UV) : (fourth < 0.f);
}

// Whether nothing of a triangle with those corners is left: below 0 at all three is below 0 all over it. Else a solid part's is met and
// tested at the hit (rt_scene.hlsli AlphaPasses); an alpha-tested part's goes as a whole [OURS OP-313 TEMP].
bool NothingLeft(bool3 cut_corners, bool masked) {
  return masked ? any(cut_corners) : all(cut_corners);
}

// The triangle of `vertex` (a part's: MAX_PART), garbage counted with `source` (true: it is to be left out); a still mesh's three
// vertices staged for 36 x `slot` (garbage's INACTIVE, as its first structure gets it: a static leaf mesh's may be built again
// from here, rt_d3d12.hpp MicromapRead; NO_SLOT: it moves, its corners are read from the vertices), a leaf's UVs from `uv`
// (NO_UVS: none). `fourth`: the three corners' fourth numbers.
bool WriteTriangle(uint thread, uint3 vertex, bool part, uint source, uint slot, uint uv, out float3 fourth) {
  const float4 a = asfloat(BuildCorner(vertex.x));
  const float4 b = asfloat(BuildCorner(vertex.y));
  const float4 c = asfloat(BuildCorner(vertex.z));
  fourth = float3(a.w, b.w, c.w);
  const bool garbage = GarbageTriangle(a.xyz, b.xyz, c.xyz, part ? MAX_PART : MAX_EDGE);
  // One that came empty, every x a NaN (the add-on's, under strips and tessellated terrain), is no garbage to report.
  if (garbage && any((uint3(asuint(a.x), asuint(b.x), asuint(c.x)) & 0x7FFFFFFFu) <= 0x7F800000u)) {
    const bool not_finite = NotFinite(a.xyz) || NotFinite(b.xyz) || NotFinite(c.xyz);
    const bool far_off = GarbageCorner(a.xyz) || GarbageCorner(b.xyz) || GarbageCorner(c.xyz);
    left_out.InterlockedAdd(not_finite ? 64u : (far_off ? 0u : (part ? 4u : 8u)), 1u);
    uint unclaimed = 0u;
    left_out.InterlockedCompareExchange(12u, 0xFFFFFFFFu, source, unclaimed);
    if (unclaimed == 0xFFFFFFFFu) {
      left_out.Store4(16u, asuint(a));
      left_out.Store4(32u, asuint(b));
      left_out.Store4(48u, asuint(c));
    }
  }
#if defined(SCENE_POSITIONS)
  // Staged for every triangle: a left-out one's too, the loop below without a branch. What orders the vertices' loads here and
  // StoreEmpty's stores is the group's AllMemoryBarrier (D3D12: a UAV's order between threads needs one with device memory).
  const uint words[9] = {asuint(a.x), asuint(a.y), asuint(a.z), asuint(b.x), asuint(b.y), asuint(b.z), asuint(c.x), asuint(c.y), asuint(c.z)};
  [unroll]
  for (uint word = 0u; word < 9u; ++word) {
    staged_positions[thread * 9u + word] = garbage ? INACTIVE.x : words[word];
  }
  staged_slots[thread] = slot;
#endif
  if (uv != NO_UVS) {
    uv_pool_written[uv] = asuint(a.w);
    uv_pool_written[uv + 1u] = asuint(b.w);
    uv_pool_written[uv + 2u] = asuint(c.w);
  }
  return garbage;
}

// After the group's barrier: a left-out triangle's vertices at `at` (their w kept), once every triangle of the group sharing them
// has read them. The helper's own piece alone: no shader writes the game's.
void StoreEmpty(uint3 vertex, uint3 at) {
  [unroll]
  for (uint corner = 0u; corner < 3u; ++corner) {
    vertices_written.Store3((vertex[corner] & CORNER_IN_PIECE) * 16u, at);
  }
}

#if defined(SCENE_POSITIONS)
// After the group's barrier: the staged words in the pool's order, one a thread at a time.
void StorePositions(uint thread) {
#if defined(CONTROL_LANE_POSITION_STORES)
  // Tests only: a thread's own three stores, as before R-2364.
  if (staged_slots[thread] != NO_SLOT) {
    [unroll]
    for (uint corner = 0u; corner < 3u; ++corner) {
      const uint from = thread * 9u + corner * 3u;
      position_pool_written.Store3(staged_slots[thread] * 36u + corner * 12u,
                                   uint3(staged_positions[from], staged_positions[from + 1u], staged_positions[from + 2u]));
    }
  }
#else
  [unroll]
  for (uint first = 0u; first < SCENE_GROUP * 9u; first += SCENE_GROUP) {
    const uint word = first + thread;
    const uint slot = staged_slots[word / 9u];
    if (slot != NO_SLOT) {
      position_pool_written.Store(slot * 36u + (word % 9u) * 4u, staged_positions[word]);
    }
  }
#endif
}
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SCENE_DATA_HLSLI_
