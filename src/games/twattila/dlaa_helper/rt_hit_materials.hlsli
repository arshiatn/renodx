/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The placed draws' materials for a ray's hit (rt_hit_material_data.hpp; R-2386), space 5: a hit's place in the TLAS finds its entry
// [NV: Donut DonutGeometryHelpers.hlsli:146, RTXPT FastHitShaders.hlsl:43-49], the entry its surface (one a draw [NV: dxvk-remix
// rtx_accel_manager.cpp:1080, :1612]), the surface its material and the draw's constants, the triangle its corners.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_HIT_MATERIALS_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_HIT_MATERIALS_HLSLI_

#include "../rt_material_forms.h"

// Of an instance of the TLAS.
struct HitEntry {
  uint4 instance[4];  // rt_material_inputs.hpp's INSTANCE words
  uint surface;       // 0: none; HIT_SURFACE_BESIDE: hit_own_surfaces, the same index; else a number in hit_surfaces
  uint3 lights;       // its own fires' first light + 1, 0: none (RTXPT SubInstanceData.h:38 has 0xFFFFFFFF for none): none yet
  float4 rows[3];     // the copy's own (Turn::ROWS_BESIDE)
};
static const uint HIT_SURFACE_BESIDE = 0x80000000u;

struct HitSurface {
  uint material;
  uint blend;  // MATERIAL_KIND_BLEND: its place in hit_blends + 1; 0: none
  uint flags;  // HIT_DRAW_*
  uint layout;  // the mesh's, rt_material_inputs.hpp Layout: its corners' words, whatever the material's kind (MATERIAL_KIND_FLOOR lies on any)
  uint padding[4];
  uint constants[24];  // by the material's kind: HIT_CONSTANT_*
};
static const uint HIT_DRAW_UNLIT = 1u;
static const uint HIT_DRAW_DISSOLVES = 2u;
static const uint HIT_DRAW_UNTEXTURED = 4u;
// MATERIAL_KIND_BRANCH, _LEAF and _BILLBOARD.
static const uint HIT_CONSTANT_TINTS = 0u;  // three colours
// MATERIAL_KIND_GRASS.
static const uint HIT_CONSTANT_GRASS_MIDDLE = 0u;
static const uint HIT_CONSTANT_GRASS_NEAR = 4u;
static const uint HIT_CONSTANT_GRASS_MIDDLE_NORMAL = 7u;
static const uint HIT_CONSTANT_GRASS_FAR_ADDITION = 9u;
static const uint HIT_CONSTANT_GRASS_FAR_SCALE = 10u;
static const uint HIT_CONSTANT_GRASS_ALPHA = 12u;
// MATERIAL_KIND_CLOTH, _SAIL, _IMPOSTER and _CAMPAIGN_TREE.
static const uint HIT_CONSTANT_CLOTH_FRONT = 0u;
static const uint HIT_CONSTANT_CLOTH_BACK = 3u;
static const uint HIT_CONSTANT_SAIL_SCALE = 6u;
static const uint HIT_CONSTANT_GAMMA = 7u;
static const uint HIT_CONSTANT_CAMPAIGN_TREE_FADE = 8u;
// MATERIAL_KIND_RIGID and _UNIT.
static const uint HIT_CONSTANT_FACTION = 0u;  // four colours
static const uint HIT_CONSTANT_DECAL_RECT = 12u;
static const uint HIT_CONSTANT_TILE_INTERVAL = 16u;

// dlaa_bridge.h RtMaterial: a MATERIAL_* form and its MATERIAL_MAP_* textures.
struct HitMaterialRecord {
  uint form;
  uint textures[MATERIAL_MAPS];
  uint padding;
};

// texture_scale, then texture_blend_PS.
struct HitBlend {
  float4 scales[9];
  float4 constants[17];
};

// The VERTEX words of a triangle's corners. Grass that the game draws once for each side is in the scene once (R-2797 [NV: Falcor 2
// importer_types.cpp:992-1022, 1057-1154]), so a hit on either side gets the kept side's corners and material: its reader turns the normal to the
// ray with rt_material.hlsli MaterialTurnNormals, as it does for every hit.
struct HitCorners {
  uint4 words[6];  // low, high
};

// The trace's.
struct HitFrame {
  uint entries_first;  // where the last trace's TLAS has its entries: hit_entries[entries_first + CommittedInstanceIndex()]
  float3 camera;
  // dlaa_bridge.h RT_FRAME_*.
  float time;
  float2 wind;
  float snow;
  uint weather;  // the game's g_weather_type is a whole number: 1 rain
  float rain_gloss;
  float rain_specular;
  float grass_fade;  // 1 / Grass Height Distance - 1
  float level_bias;  // rt_material.hlsli MaterialLevelBias of the frame's display and render sizes
  uint padding[3];
};
static const uint HIT_NO_ENTRIES = 0xFFFFFFFFu;

#if !defined(HIT_MATERIALS_WRITTEN)
StructuredBuffer<HitEntry> hit_entries : register(t0, space5);  // two halves, the last trace's at HitFrame::entries_first
StructuredBuffer<HitSurface> hit_own_surfaces : register(t21, space5);
StructuredBuffer<HitBlend> hit_blends : register(t16, space5);
StructuredBuffer<HitCorners> hit_corners : register(t4, space5);  // at a still triangle's place in position_pool
StructuredBuffer<HitFrame> hit_frame : register(t8, space5);
#endif
StructuredBuffer<HitMaterialRecord> hit_materials : register(t3, space5);

// Which kind's words the corners of a layout (rt_material_inputs.hpp Layout) hold; 0: none.
static const uint HIT_LAYOUTS = 14u;
static const uint HIT_LAYOUT_KINDS[HIT_LAYOUTS] = {
    0u, MATERIAL_KIND_RIGID, MATERIAL_KIND_BLEND, MATERIAL_KIND_BRANCH, MATERIAL_KIND_LEAF, MATERIAL_KIND_UNIT, MATERIAL_KIND_GRASS, MATERIAL_KIND_CLOTH,
    MATERIAL_KIND_SAIL, MATERIAL_KIND_ROPE, MATERIAL_KIND_IMPOSTER, MATERIAL_KIND_BILLBOARD, MATERIAL_KIND_CAMPAIGN_PLANT, MATERIAL_KIND_CAMPAIGN_TREE,
};

#if defined(MATERIAL_INPUTS)
// `words`: a triangle's corners with its copy's words, as rt_material.hlsli's MaterialUnpack and MaterialVectors read them; `i`: the caller's
// loop number. A macro: as a function it gave every pass that reads the hits' materials other bytes (dxc orders an inlined function's blocks
// otherwise). Whole before its loop: dxc carries an unset one around the paths' vertex loop.
#define HIT_CORNER_WORDS(words, i, corners, entry, object_to_world) \
  MaterialWords words = (MaterialWords)0;                           \
  for (i = 0u; i < 3u; ++i) {                                       \
    words.low[i] = corners.words[2u * i];                           \
    words.high[i] = corners.words[(2u * i) + 1u];                   \
    words.rows[i] = entry.rows[i];                                  \
  }                                                                 \
  words.instance = entry.instance;                                  \
  words.placement = object_to_world;

// The draw's constants as rt_material.hlsli reads them.
MaterialDraw HitMaterialDraw(HitSurface surface, uint form) {
  const uint kind = form & MATERIAL_KIND;
  const float4 values[6] = {
      asfloat(uint4(surface.constants[0], surface.constants[1], surface.constants[2], surface.constants[3])),
      asfloat(uint4(surface.constants[4], surface.constants[5], surface.constants[6], surface.constants[7])),
      asfloat(uint4(surface.constants[8], surface.constants[9], surface.constants[10], surface.constants[11])),
      asfloat(uint4(surface.constants[12], surface.constants[13], surface.constants[14], surface.constants[15])),
      asfloat(uint4(surface.constants[16], surface.constants[17], surface.constants[18], surface.constants[19])),
      asfloat(uint4(surface.constants[20], surface.constants[21], surface.constants[22], surface.constants[23])),
  };
  MaterialDraw draw = (MaterialDraw)0;
  draw.unlit = (surface.flags & HIT_DRAW_UNLIT) != 0u;
  draw.dissolves = (surface.flags & HIT_DRAW_DISSOLVES) != 0u;
  draw.untextured = (surface.flags & HIT_DRAW_UNTEXTURED) != 0u;
  if (kind == MATERIAL_KIND_RIGID || kind == MATERIAL_KIND_UNIT) {
    draw.faction[0] = values[0].xyz;
    draw.faction[1] = float3(values[0].w, values[1].xy);
    draw.faction[2] = float3(values[1].zw, values[2].x);
    draw.faction[3] = values[2].yzw;
    draw.decal_rect = values[3];
    draw.tile_interval = values[4].xy;
  } else if (kind == MATERIAL_KIND_BRANCH || kind == MATERIAL_KIND_LEAF || kind == MATERIAL_KIND_BILLBOARD) {
    draw.tints[0] = values[0].xyz;
    draw.tints[1] = float3(values[0].w, values[1].xy);
    draw.tints[2] = float3(values[1].zw, values[2].x);
  } else if (kind == MATERIAL_KIND_GRASS) {
    draw.grass_middle = values[0];
    draw.grass_near = values[1].xyz;
    draw.grass_middle_normal = float2(values[1].w, values[2].x);
    draw.grass_far_addition = values[2].y;
    draw.grass_far_scale = values[2].zw;
    draw.grass_alpha = values[3].xy;
  } else {
    draw.cloth_front = values[0].xyz;
    draw.cloth_back = float3(values[0].w, values[1].xy);
    draw.sail_scale = values[1].z;
    draw.gamma = values[1].w;
    draw.campaign_tree_fade = values[2].x;
  }
  return draw;
}
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_HIT_MATERIALS_HLSLI_
