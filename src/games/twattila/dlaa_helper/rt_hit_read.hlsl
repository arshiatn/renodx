/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Recorder builds' check of the draws' materials (rt_hit_read.hpp): for each asked ray everything a hit can read of its material, as
// rt_hit_materials.hlsli says to find it.
// Build (build.ps1, recorder builds): dxc -T cs_6_5 -Fh rt_hit_read.h -Vn RT_HIT_READ; with -T cs_6_9 -D OPACITY_MICROMAPS rt_hit_read_omm,
// for a TLAS that may be micromapped (rt_probe.cs_6_5.hlsl says why).
#include "./rt_corner_places.h"
#include "./rt_hit_materials.hlsli"
#include "./rt_hit_textures.hlsli"

// rt_hit_read.hpp's.
struct Ray {
  float3 origin;
  float reach;
  float3 direction;
  uint ring;  // a planted fault: the surface is this one of the frame's, not the one beside the entry
};
struct Answer {
  uint4 hit;  // 1: met, its place in the TLAS, its record, its triangle
  HitEntry entry;
  HitSurface surface;
  HitMaterialRecord material;
  HitCorners corners;
  HitBlend blend;
  HitFrame frame;
  float4 texel;   // of its colour map's coarsest level
  uint4 texture;  // that map's HitTextureEntry
  float4 fine;    // of its finest level on the card
};

RaytracingAccelerationStructure scene : register(t0);
Buffer<uint4> records : register(t3);
ByteAddressBuffer rays : register(t8);
ByteAddressBuffer position_pool : register(t18);
StructuredBuffer<HitSurface> hit_surfaces : register(t2, space5);
RWStructuredBuffer<Answer> answers : register(u0, space1);

cbuffer Dispatch : register(b1) {
  uint ray_count;
  uint planted_half;  // a planted fault: where the entries are, in place of the frame's; HALF_AS_SAID: none
};
static const uint HALF_AS_SAID = 0xFFFFFFFEu;
static const uint RECORD_ENTRY = 4096u;  // rt_scene.hlsli
static const uint RECORD_MASKED = 1u;
static const uint RECORD_STRIPS = 512u;

[numthreads(1, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const Ray ray = rays.Load<Ray>(id.x * 32u);
  Answer answer = (Answer)0;
  answer.frame = hit_frame[0];
#if defined(OPACITY_MICROMAPS)
  RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES, RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS> query;
#else
  RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> query;
#endif
  RayDesc desc;
  desc.Origin = ray.origin;
  desc.TMin = 0.f;
  desc.Direction = ray.direction;
  desc.TMax = ray.reach;
#if defined(SEE_THROUGH)
  query.TraceRayInline(see_through_scene, RAY_FLAG_CULL_BACK_FACING_TRIANGLES, 0xFFu, desc);  // as rt_see_through.hlsl
#else
  query.TraceRayInline(scene, RAY_FLAG_NONE, 0xFFu, desc);
#endif
  query.Proceed();
  if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
    const uint record = query.CommittedInstanceID() + query.CommittedGeometryIndex();
    answer.hit = uint4(1u, query.CommittedInstanceIndex(), record, query.CommittedPrimitiveIndex());
    const uint entries_first = (planted_half == HALF_AS_SAID) ? answer.frame.entries_first : planted_half;
    const bool moving = ((records[record].z >> 16) & RECORD_ENTRY) != 0u;
    if (moving || entries_first != HIT_NO_ENTRIES) {
      uint at = entries_first + query.CommittedInstanceIndex();
      uint corner = 0u;
      if (moving) {
        const uint2 word = hit_words[record];
        const HitSurface drawn = hit_surfaces[word.x];
        // rt_material_hits.hlsli ReadHitEntry: a rope's strips read the drawn ribbon's corners.
        const bool strips = ((records[record].z >> 16) & (RECORD_MASKED | RECORD_STRIPS)) == RECORD_STRIPS;
        const uint triangle_there = strips ? (query.CommittedPrimitiveIndex() >> 2) * 2u : query.CommittedPrimitiveIndex();
        corner = (position_pool.Load(CORNER_PLACES_OFFSET + record * 8u) & CORNER_IN_PIECE) - (drawn.first_vertex & CORNER_IN_PIECE)
                 + triangle_there * 3u;
        at = word.y + corner / max(drawn.instance_corners, 1u);
        corner += drawn.first_value;
      }
      answer.entry = hit_entries[at];
      if (answer.entry.surface != 0u) {
        if (ray.ring != 0u) {
          answer.surface = hit_surfaces[ray.ring];
        } else if (answer.entry.surface == HIT_SURFACE_BESIDE) {
          answer.surface = hit_own_surfaces[at];
        } else {
          answer.surface = hit_surfaces[answer.entry.surface];
        }
        answer.material = hit_materials[answer.surface.material];
        if (moving) {
          for (uint i = 0u; i < 3u; ++i) {
#if defined(SEE_THROUGH)
            const HitCorner values = layer_values[corner + i];
#else
            const HitCorner values = hit_moving_values[corner + i];
#endif
            answer.corners.words[2u * i] = values.low;
            answer.corners.words[(2u * i) + 1u] = values.high;
          }
        } else {
          answer.corners = hit_corners[records[record].y + query.CommittedPrimitiveIndex()];
        }
        if (answer.surface.blend != 0u) answer.blend = hit_blends[answer.surface.blend - 1u];
        const HitTextureEntry map = hit_texture_table[answer.material.textures[MATERIAL_MAP_DIFFUSE] & MATERIAL_TEXTURE_NUMBER];
        answer.texture = uint4(map.descriptor, map.first_mip, map.mips, map.size);
        if (map.mips != 0u) {
          answer.texel = hit_texture_views[NonUniformResourceIndex(map.descriptor)].Load(int3(0, 0, map.mips - 1u - map.first_mip));
          answer.fine = hit_texture_views[NonUniformResourceIndex(map.descriptor)].Load(int3(0, 0, 0));
        }
      }
    }
  }
  answers[id.x] = answer;
}
