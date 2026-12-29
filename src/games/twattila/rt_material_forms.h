/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// How a G-buffer writer of the game makes its material, for the decode at ray hits (dlaa_helper/rt_material.hlsli): one form a
// writer (rt_material_form_table.hpp), its kind in the lowest four bits and the layers it has above them. C++ and HLSL.
#ifndef SRC_GAMES_TWATTILA_RT_MATERIAL_FORMS_H_
#define SRC_GAMES_TWATTILA_RT_MATERIAL_FORMS_H_

#ifdef __cplusplus
#include <array>
#include <cstdint>
#endif

#define MATERIAL_KIND                0xFu
// The game's debug views and atlas makers: no decode, Remix's legacy material. 0 is a form: a writer that has none
// (rt_material_form_table.hpp) must not be decoded.
#define MATERIAL_KIND_FLOOR          0u
#define MATERIAL_KIND_RIGID          1u
#define MATERIAL_KIND_UNIT           2u
#define MATERIAL_KIND_BRANCH         3u
#define MATERIAL_KIND_LEAF           4u
#define MATERIAL_KIND_GRASS          5u
#define MATERIAL_KIND_CLOTH          6u
#define MATERIAL_KIND_SAIL           7u
#define MATERIAL_KIND_ROPE           8u
#define MATERIAL_KIND_IMPOSTER       9u
#define MATERIAL_KIND_BILLBOARD      10u
#define MATERIAL_KIND_CAMPAIGN_PLANT 11u
#define MATERIAL_KIND_CAMPAIGN_TREE  12u
#define MATERIAL_KIND_BLEND          13u
// A rock that adds its colour, normal and weight to the ground's sums (MATERIAL_KIND_RIGID's layers): the game's join of the ground finishes
// its material (rt_material_hits.hlsli).
#define MATERIAL_KIND_ROCK           15u
// Water in the rays' scene (rt_water.hpp): no colour, only the share of the light that it mirrors and what a way under it leaves.
#define MATERIAL_KIND_WATER          14u

// With MATERIAL_KIND_WATER alone: the battle's rivers and planes, which the game lets mirror 15 %. Without it: 2 %.
#define MATERIAL_WATER_GAME_RIVER 0x10u
#define MATERIAL_WATER_SEA        0x20u  // the seas' and lakes' law: the light goes by the way under water alone, a river's by the depth too

#define MATERIAL_FACTION      0x10u    // a colour mask and three faction colours
#define MATERIAL_BODY         0x20u    // a unit's skin: no colours of its own, a fourth faction colour over it
#define MATERIAL_SKIN         0x40u    // MATERIAL_BODY that stores the skin mask and a linear colour: its shine is grey
#define MATERIAL_DECAL        0x80u
#define MATERIAL_DECAL_ARRAY  0x100u   // MATERIAL_DECAL, one of an array's slices
#define MATERIAL_DIRT         0x200u
#define MATERIAL_BLOOD        0x400u
#define MATERIAL_FIRE         0x800u
#define MATERIAL_TILED_DIRT   0x1000u
#define MATERIAL_VERTEX_GLOSS 0x2000u  // gloss and reflectance are the vertex colour's alpha
#define MATERIAL_RAIN         0x4000u
#define MATERIAL_SNOW         0x8000u
#define MATERIAL_TDD_WEATHER  0x10000u  // The Dawnless Days' own rain and snow
#define MATERIAL_DIVIDES      0x20000u  // the colour is divided by the alpha the writer tests
#define MATERIAL_WIND         0x40000u  // two scrolling normal maps
#define MATERIAL_SYMBOL       0x80000u  // a sail's emblem
#define MATERIAL_UNLIT        0x100000u  // the colour map alone, as it is stored
#define MATERIAL_CUTS         0x200000u  // the writer or its depth pre-pass cuts; without it nothing of the surface is cut
#define MATERIAL_NO_CLIP      0x400000u  // a unit's writer that cuts, but not by its colour map
#define MATERIAL_SAMPLES      0x800000u  // a unit's MSAA build: its alpha is the shaded one, blood and fire fill the holes
#define MATERIAL_CAMERA_CUT   0x1000000u  // The Dawnless Days' far trees whose card is gone where the camera is near the tree
#define MATERIAL_SHROUD       0x4000000u  // the campaign's fog of war over its colour (0x2000000 is another branch's)
#define MATERIAL_BLACK_HOLES  0x8000000u  // a record's alone, no writer's: its colour map is BC1, black where it is cut (0x2000000, 0x4000000: other branches')
#define MATERIAL_SECOND_COLOUR 0x10000000u  // a second colour map at the second UV, over the whole colour (rigidambientmap*)
// For the wiring of MATERIAL_CAMERA_CUT: tree_camera = tree_billboard_constants byte 52 (3 floats), tree_range = bytes 64 and 68. The
// camera is the one of the card's last draw, on purpose: the game's own card-or-tree choice goes with that draw. The cut must run in
// the candidate's alpha test (with DIFFUSE, DISSOLVE, BURNT), the decode comes after the hit is taken. It moves with the camera, so no
// micromap may hold it: an instance whose card is nearer than tree_range.y has its micromaps disabled by the instance flag and is not
// opaque [NV: OMM integration_guide.md:242].

// rt_material_inputs.hpp Layout::RIGID, the one layout whose vectors a hit turns by its instance's rows (Turn::ROWS_BESIDE).
#define MATERIAL_LAYOUT_RIGID 1u

// The textures of a form, in rt_material.hpp's Role order (its first 34 roles) and the two after them.
#define MATERIAL_MAP_DIFFUSE         0u
#define MATERIAL_MAP_NORMAL          1u
#define MATERIAL_MAP_GLOSS           2u
#define MATERIAL_MAP_SPECULAR        3u
#define MATERIAL_MAP_COLOUR_MASK     4u
#define MATERIAL_MAP_SKIN_MASK       5u
#define MATERIAL_MAP_FIRE            6u
#define MATERIAL_MAP_BURNT           7u
#define MATERIAL_MAP_DAMAGED         8u
#define MATERIAL_MAP_DISSOLVE        9u
#define MATERIAL_MAP_ALPHA_MASK      10u
#define MATERIAL_MAP_DETAIL          11u
#define MATERIAL_MAP_SECOND_COLOUR   MATERIAL_MAP_DETAIL  // no writer has both
#define MATERIAL_MAP_ALPHA           12u
#define MATERIAL_MAP_SYMBOL          13u
#define MATERIAL_MAP_DECAL_MASK      14u
#define MATERIAL_MAP_DECAL_DIFFUSE   15u
#define MATERIAL_MAP_DECAL_NORMAL    16u
#define MATERIAL_MAP_DECAL_DIFFUSES  17u  // the arrays
#define MATERIAL_MAP_DECAL_NORMALS   18u
#define MATERIAL_MAP_DIRT            19u
#define MATERIAL_MAP_DIRT_MASK       20u
#define MATERIAL_MAP_BLOOD           21u
#define MATERIAL_MAP_SNOW_NORMALS    22u
#define MATERIAL_MAP_TREE_NORMALS    23u
#define MATERIAL_MAP_WIND_0          24u
#define MATERIAL_MAP_WIND_1          25u
#define MATERIAL_MAP_BLEND_0         26u  // to 33
#define MATERIAL_MAP_MIDDLE_COLOUR   34u  // the ground's details under grass (Role TERRAIN_MIDDLE_COLOUR and on)
#define MATERIAL_MAP_MIDDLE_NORMAL   35u
#define MATERIAL_MAP_NEAR_COLOUR     36u
#define MATERIAL_MAP_FAR_DIFFUSE     37u
#define MATERIAL_MAPS                38u

// A texture in a material's record: its number (HIT_TEXTURE_COUNT), how the game's sampler of the same name (the decal arrays':
// s_decal_diffuse, s_decal_normal) addresses it, D3D's mode - 1 (wrap, mirror, clamp, border) for U, then V, and an array's
// layers. The four address bits are a pair of modes, U = number & 3, V = number >> 2 [NV: Remix keeps each material's sampler]: a
// hit picks among the static samplers by them (rt_scene.hlsli SAMPLE_ADDRESSED; D3D12 has no arrays of static samplers).
#define MATERIAL_TEXTURE_NUMBER 0xFFFFu
#define MATERIAL_ADDRESS_SHIFT  16u
#define MATERIAL_SAMPLERS       16u
#define MATERIAL_LAYERS_SHIFT   20u

// The draw's constants, in rt_material.hpp's Constant order: where dlaa_bridge.h RtSurface::places_row has each one's place.
#define MATERIAL_CONSTANT_UNLIT                   0u
#define MATERIAL_CONSTANT_DISSOLVE_ENABLE         1u
#define MATERIAL_CONSTANT_UNTEXTURED              2u
#define MATERIAL_CONSTANT_SECOND_UV_TILE_INTERVAL 3u
#define MATERIAL_CONSTANT_DECAL_UV_RECT           4u
#define MATERIAL_CONSTANT_FACTION_COLOURS         6u
#define MATERIAL_CONSTANT_TREE_TINTS              7u
#define MATERIAL_CONSTANT_LEAF_TINTS              9u
#define MATERIAL_CONSTANT_CAMPAIGN_TREE_FADE      10u
#define MATERIAL_CONSTANT_GRASS_ALPHA             11u
#define MATERIAL_CONSTANT_GRASS_FAR_ADDITION      12u
#define MATERIAL_CONSTANT_GRASS_FAR_SCALE         13u
#define MATERIAL_CONSTANT_CLOTH_FRONT_COLOUR      14u
#define MATERIAL_CONSTANT_CLOTH_BACK_COLOUR       15u
#define MATERIAL_CONSTANT_SAIL_SCALE              16u
#define MATERIAL_CONSTANT_OUTPUT_GAMMA            17u
#define MATERIAL_CONSTANT_BLEND_BUFFER            18u  // whole buffers from here on
#define MATERIAL_CONSTANT_BLEND_SCALES_BUFFER     19u
#define MATERIAL_CONSTANT_HEIGHT_BUFFER           20u
#define MATERIAL_CONSTANT_SEA_BED_LIGHT_SCATTER   36u  // water's three, behind the frame's constants
#define MATERIAL_CONSTANT_REFRACTION_LIGHT_SCATTER 37u
#define MATERIAL_CONSTANT_TRANSPARENCY_SCALE      38u

// The ground's at a hit (dlaa_helper/rt_terrain_join.hlsli): the registers of its buffer. The levels, a frame's words (the join's form + 1, 0:
// the game drew none; the whole-map layer's blends), its textures in TERRAIN_MAP_* order as a material's (PackMaterialTexture), then the
// game's constants, each buffer of TERRAIN_CONSTANTS_* as long as the join reads it. The add-on sends the last part as it is here.
#define GROUND_LEVELS             0u  // 8
#define GROUND_FRAME              8u
#define GROUND_MAPS               9u  // 4
#define GROUND_MAP_COUNT          14u
#define GROUND_MAP_GLOBAL_BLEND   12u  // these two are read at their largest mip alone
#define GROUND_MAP_SHROUD         13u
#define GROUND_CONSTANTS          13u
#define GROUND_CONSTANTS_CAMERA   30u  // camera_VS_PS
#define GROUND_CONSTANTS_WEATHER  4u
#define GROUND_CONSTANTS_HEIGHT   6u
#define GROUND_CONSTANTS_SURFACE  8u
#define GROUND_CONSTANTS_ARRAY    405u  // to g_sea_texture_index
#define GROUND_CONSTANTS_MAPPING  2048u
#define GROUND_CONSTANTS_GLOBAL   32u
#define GROUND_CONSTANTS_SHROUD   5u  // g_shroud_enabled, the world's bounds, .., the inset
#define GROUND_CONSTANT_REGISTERS 2538u  // of all eight
#define GROUND_REGISTERS          (GROUND_CONSTANTS + GROUND_CONSTANT_REGISTERS)

// The last trace's of the hits' materials, for the rays in its scene (dlaa_helper/rt_material_hits.hlsli hit_last), in bytes: its HitFrame, the
// entries of what moved, each record's word.
#define HIT_LAST_MOVING_FIRST   64u  // behind HitFrame: hit_entries' first of what moves
#define HIT_LAST_ENTRIES        128u
#define HIT_LAST_ENTRY_BYTES    128u
#define HIT_LAST_MOVING_ENTRIES 65536u
#define HIT_LAST_WORDS          (HIT_LAST_ENTRIES + HIT_LAST_MOVING_ENTRIES * HIT_LAST_ENTRY_BYTES)

#ifdef __cplusplus
namespace twattila::rt_material {

constexpr std::array<uint32_t, 8> GROUND_BUFFER_REGISTERS = {GROUND_CONSTANTS_CAMERA, GROUND_CONSTANTS_WEATHER, GROUND_CONSTANTS_HEIGHT, GROUND_CONSTANTS_SURFACE,
                                                             GROUND_CONSTANTS_ARRAY, GROUND_CONSTANTS_MAPPING, GROUND_CONSTANTS_GLOBAL, GROUND_CONSTANTS_SHROUD};
static_assert(GROUND_CONSTANTS_CAMERA + GROUND_CONSTANTS_WEATHER + GROUND_CONSTANTS_HEIGHT + GROUND_CONSTANTS_SURFACE + GROUND_CONSTANTS_ARRAY
                  + GROUND_CONSTANTS_MAPPING + GROUND_CONSTANTS_GLOBAL + GROUND_CONSTANTS_SHROUD
              == GROUND_CONSTANT_REGISTERS);

// D3D's sampler when the game binds none clamps; mirror-once lies nearest to clamp.
constexpr uint32_t MaterialAddress(uint32_t mode) { return mode >= 1u && mode <= 4u ? mode - 1u : 2u; }

// `address_u`, `address_v`: D3D11_TEXTURE_ADDRESS_MODE's or D3D12's numbers (they are the same), 0 with no sampler bound.
// `layers`: the array's.
constexpr uint32_t PackMaterialTexture(uint32_t number, uint32_t address_u, uint32_t address_v, uint32_t layers) {
  return number | ((MaterialAddress(address_u) | (MaterialAddress(address_v) << 2u)) << MATERIAL_ADDRESS_SHIFT) | (layers << MATERIAL_LAYERS_SHIFT);
}

}  // namespace twattila::rt_material
#endif

#endif  // SRC_GAMES_TWATTILA_RT_MATERIAL_FORMS_H_
