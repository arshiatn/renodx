/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The frame's draws' constants (rt_hit_material_data.hpp), a thread a draw: out of the registers its pixel shader's buffers were
// streamed into (rt_surface_constants.vs_4_0.hlsl), each from the place that shader keeps it at, into the draw's surface.
#define HIT_MATERIALS_WRITTEN
#include "./rt_hit_materials.hlsli"

// dlaa_bridge.h RtSurface, with what the helper adds.
struct Job {
  uint material;
  uint constants_first;  // register
  uint registers;
  uint places_row;
  uint layout;
  uint blend;  // HitSurface::blend
  uint blend_new;
  uint rock_blends;
  uint first_value;
  uint instance_corners;
  uint first_vertex;
  uint unused;
};
ByteAddressBuffer jobs : register(t8);
StructuredBuffer<uint4> hit_constants : register(t15, space5);
ByteAddressBuffer hit_places : register(t17, space5);  // dlaa_bridge.h RT_CONSTANT_ROWS rows, a byte a MATERIAL_CONSTANT_*
RWStructuredBuffer<HitSurface> surfaces_written : register(u1, space5);
RWStructuredBuffer<HitBlend> blends_written : register(u3, space5);
#if defined(MATERIAL_BLEND_CHECK)
RWByteAddressBuffer blend_changes : register(u0, space1);
#endif

cbuffer Dispatch : register(b1) {
  uint first_surface;
  uint job_count;
};

static const uint PLACE_ROW_BYTES = 48u;  // dlaa_bridge.h RT_CONSTANT_ROW_BYTES
static const uint NO_PLACE = 0xFFu;

// The `index`th word of a constant; 0: the draw has none.
uint ReadWord(Job job, uint constant, uint index) {
  const uint place = (hit_places.Load(job.places_row * PLACE_ROW_BYTES + (constant & ~3u)) >> (8u * (constant & 3u))) & 0xFFu;
  const uint word = place + index;
  if (place == NO_PLACE || word >= job.registers * 4u) return 0u;
  return hit_constants[job.constants_first + word / 4u][word & 3u];
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= job_count) return;
  const Job job = jobs.Load<Job>(id.x * 48u);
  const uint kind = hit_materials[job.material].form & MATERIAL_KIND;
  HitSurface surface = (HitSurface)0;
  surface.material = job.material;
  surface.layout = job.layout;
  surface.rock_blends = job.rock_blends;
  surface.first_vertex = job.first_vertex;
  surface.first_value = job.first_value;
  surface.instance_corners = job.instance_corners;
  uint i;
  if (kind != MATERIAL_KIND_FLOOR) {
    // Floats in the game's buffer.
    surface.flags = (asfloat(ReadWord(job, MATERIAL_CONSTANT_UNLIT, 0u)) != 0.f ? HIT_DRAW_UNLIT : 0u)
                    | (asfloat(ReadWord(job, MATERIAL_CONSTANT_DISSOLVE_ENABLE, 0u)) != 0.f ? HIT_DRAW_DISSOLVES : 0u)
                    | (asfloat(ReadWord(job, MATERIAL_CONSTANT_UNTEXTURED, 0u)) != 0.f ? HIT_DRAW_UNTEXTURED : 0u);
  }
  if (kind == MATERIAL_KIND_RIGID || kind == MATERIAL_KIND_UNIT || kind == MATERIAL_KIND_ROCK) {
    for (i = 0u; i < 12u; ++i) surface.constants[HIT_CONSTANT_FACTION + i] = ReadWord(job, MATERIAL_CONSTANT_FACTION_COLOURS, (i / 3u) * 4u + i % 3u);
    for (i = 0u; i < 4u; ++i) surface.constants[HIT_CONSTANT_DECAL_RECT + i] = ReadWord(job, MATERIAL_CONSTANT_DECAL_UV_RECT, i);
    for (i = 0u; i < 2u; ++i) surface.constants[HIT_CONSTANT_TILE_INTERVAL + i] = ReadWord(job, MATERIAL_CONSTANT_SECOND_UV_TILE_INTERVAL, i);
  } else if (kind == MATERIAL_KIND_BRANCH || kind == MATERIAL_KIND_LEAF || kind == MATERIAL_KIND_BILLBOARD) {
    // A writer has one of the two.
    for (i = 0u; i < 9u; ++i) {
      const uint word = (i / 3u) * 4u + i % 3u;
      surface.constants[HIT_CONSTANT_TINTS + i] = ReadWord(job, MATERIAL_CONSTANT_TREE_TINTS, word) | ReadWord(job, MATERIAL_CONSTANT_LEAF_TINTS, word);
    }
  } else if (kind == MATERIAL_KIND_GRASS) {
    // ps_height_map_cb: g_mid_distance_details at byte 0, g_near_distance_details at 16, g_mid_distance_normal_strength at 32,
    // g_mid_distance_slope at 36.
    for (i = 0u; i < 4u; ++i) surface.constants[HIT_CONSTANT_GRASS_MIDDLE + i] = ReadWord(job, MATERIAL_CONSTANT_HEIGHT_BUFFER, i);
    for (i = 0u; i < 3u; ++i) surface.constants[HIT_CONSTANT_GRASS_NEAR + i] = ReadWord(job, MATERIAL_CONSTANT_HEIGHT_BUFFER, 4u + i);
    surface.constants[HIT_CONSTANT_GRASS_MIDDLE_NORMAL] = ReadWord(job, MATERIAL_CONSTANT_HEIGHT_BUFFER, 9u);
    surface.constants[HIT_CONSTANT_GRASS_MIDDLE_NORMAL + 1u] = ReadWord(job, MATERIAL_CONSTANT_HEIGHT_BUFFER, 8u);
    surface.constants[HIT_CONSTANT_GRASS_FAR_ADDITION] = ReadWord(job, MATERIAL_CONSTANT_GRASS_FAR_ADDITION, 0u);
    for (i = 0u; i < 2u; ++i) surface.constants[HIT_CONSTANT_GRASS_FAR_SCALE + i] = ReadWord(job, MATERIAL_CONSTANT_GRASS_FAR_SCALE, i);
    for (i = 0u; i < 2u; ++i) surface.constants[HIT_CONSTANT_GRASS_ALPHA + i] = ReadWord(job, MATERIAL_CONSTANT_GRASS_ALPHA, i);
  } else if (kind == MATERIAL_KIND_BLEND) {
    if (job.blend != 0u) {
      surface.blend = job.blend;
      HitBlend blend = (HitBlend)0;
      for (i = 0u; i < 9u; ++i) {
        blend.scales[i] = asfloat(uint4(ReadWord(job, MATERIAL_CONSTANT_BLEND_SCALES_BUFFER, i * 4u), ReadWord(job, MATERIAL_CONSTANT_BLEND_SCALES_BUFFER, i * 4u + 1u),
                                        ReadWord(job, MATERIAL_CONSTANT_BLEND_SCALES_BUFFER, i * 4u + 2u), ReadWord(job, MATERIAL_CONSTANT_BLEND_SCALES_BUFFER, i * 4u + 3u)));
      }
      for (i = 0u; i < 17u; ++i) {
        blend.constants[i] = asfloat(uint4(ReadWord(job, MATERIAL_CONSTANT_BLEND_BUFFER, i * 4u), ReadWord(job, MATERIAL_CONSTANT_BLEND_BUFFER, i * 4u + 1u),
                                           ReadWord(job, MATERIAL_CONSTANT_BLEND_BUFFER, i * 4u + 2u), ReadWord(job, MATERIAL_CONSTANT_BLEND_BUFFER, i * 4u + 3u)));
      }
#if defined(MATERIAL_BLEND_CHECK)
      const HitBlend before = blends_written[job.blend - 1u];
      bool changed = false;
      for (i = 0u; i < 9u; ++i) changed = changed || any(asuint(before.scales[i]) != asuint(blend.scales[i]));
      for (i = 0u; i < 17u; ++i) changed = changed || any(asuint(before.constants[i]) != asuint(blend.constants[i]));
      if (changed && job.blend_new == 0u) blend_changes.InterlockedAdd(0u, 1u);
#endif
      blends_written[job.blend - 1u] = blend;
    }
  } else if (kind == MATERIAL_KIND_WATER) {
    // What the game's water leaves of the bed's light (aa_rr_guides.cs_5_0.hlsl BedShare) as a loss a metre: a river's colour ^ depth x its share ^
    // way, a sea's by the way alone, there and back in one [FORCED: her sigma is one way, on each part of a path (RTXPT PathTracerHandleHit.hlsli
    // :239-247); the game's numbers mean both].
    const uint water_form = hit_materials[job.material].form;
    const float3 scatter = asfloat(uint3(ReadWord(job, MATERIAL_CONSTANT_SEA_BED_LIGHT_SCATTER, 0u), ReadWord(job, MATERIAL_CONSTANT_SEA_BED_LIGHT_SCATTER, 1u),
                                         ReadWord(job, MATERIAL_CONSTANT_SEA_BED_LIGHT_SCATTER, 2u)));
    const float refraction = asfloat(ReadWord(job, MATERIAL_CONSTANT_REFRACTION_LIGHT_SCATTER, 0u));
    const bool sea = (water_form & MATERIAL_WATER_SEA) != 0u;
    const float3 loss = sea ? 2.f * asfloat(ReadWord(job, MATERIAL_CONSTANT_TRANSPARENCY_SCALE, 0u)) * (1.f - scatter * refraction) : -log(max(scatter, 1e-4f));
    surface.constants[HIT_CONSTANT_WATER_F0] = asuint(((water_form & MATERIAL_WATER_GAME_RIVER) != 0u) ? 0.15f : 0.02f);
    for (i = 0u; i < 3u; ++i) surface.constants[HIT_CONSTANT_WATER_LOSS + i] = asuint(loss[i]);
    surface.constants[HIT_CONSTANT_WATER_LOSS_WAY] = asuint(sea ? -1.f : max(-log(max(refraction, 1e-4f)), 0.f));
  } else if (kind != MATERIAL_KIND_FLOOR) {
    for (i = 0u; i < 3u; ++i) {
      surface.constants[HIT_CONSTANT_CLOTH_FRONT + i] = ReadWord(job, MATERIAL_CONSTANT_CLOTH_FRONT_COLOUR, i);
      surface.constants[HIT_CONSTANT_CLOTH_BACK + i] = ReadWord(job, MATERIAL_CONSTANT_CLOTH_BACK_COLOUR, i);
    }
    surface.constants[HIT_CONSTANT_SAIL_SCALE] = ReadWord(job, MATERIAL_CONSTANT_SAIL_SCALE, 0u);
    surface.constants[HIT_CONSTANT_GAMMA] = ReadWord(job, MATERIAL_CONSTANT_OUTPUT_GAMMA, 0u);
    surface.constants[HIT_CONSTANT_CAMPAIGN_TREE_FADE] = ReadWord(job, MATERIAL_CONSTANT_CAMPAIGN_TREE_FADE, 0u);
  }
  surfaces_written[first_surface + id.x] = surface;
}
