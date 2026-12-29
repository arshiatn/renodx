/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "./rt_material_forms.h"
#include "./rt_material_writers.hpp"

// What a ray hit needs of the game's vertex shaders (R-2386): each output that a pixel shader of the family reads
// (rt_material_writers.hpp), where it comes from and, for the ones the captures keep, its words: 8 a vertex
// (rt_capture_values.hlsli, the *_values capture versions) and 16 an instance (the *_values rows versions). The one table
// that the capture's tests, the hits' decode and the shader coverage check read. The classes are proven from the shaders'
// listings (test/tw_hit_materials).
namespace twattila::rt_material {

constexpr size_t VERTEX_WORDS = 8;
constexpr size_t INSTANCE_WORDS = 16;

enum class Source : uint8_t {
  VERTEX,     // kept a vertex
  INSTANCE,   // kept an instance (constant over its triangles)
  POSITION,   // of the world position: from the hit point
  DERIVED,    // of the vertex's words and the draw's constants: (UV - offset) / scale, at the hit
  CONSTANT,   // the same for every vertex (a literal, the frame's wind)
  SCREEN,     // of the clip position: none at a hit (the dissolve's pattern)
  OBJECT_ID,  // the game's picking id: no material
};

enum class Encoding : uint8_t {
  FLOAT,
  UNORM8,     // four 8-bit codes a word, `byte` the first component's
  DIRECTION,  // a unit vector: an octahedral pair of signed 16-bit numbers a word, in the space of the kept positions
  // A vector the game's vertex shader hands out with its length (its pixel shader normalizes after the interpolation, so
  // three corners' lengths weigh their directions): its direction as above, its length one of LENGTHS_WORD's three.
  VECTOR,
  // A vector as the mesh stores it, its three 8-bit codes from the lowest byte up, each code x 2 / 255 - 1: exact. Where the
  // game turns it by skewed rows, a rounded direction's error would grow with them.
  CODES,
  FLOAT_VECTOR,  // a vector as the game's vertex shader hands it out, its length too: three 32-bit floats, exact
  HALF,  // a 16-bit float as the mesh has it, two a word: exact
  // A vector and its fourth number as the mesh stores them, four 16-bit floats in two words: exact (Turn::OWN_ROWS).
  HALF_VECTOR,
};

// The vertex formats (DXGI_FORMAT: R8G8B8A8_UNORM, B8G8R8A8_UNORM, B8G8R8X8_UNORM) whose codes UNORM8 and CODES keep exactly.
// Any other format of such an input (S4 has the draw's input layout): the hit takes the floor material, with one log line.
constexpr std::array<uint32_t, 3> CODE_FORMATS = {28, 87, 88};
// The same for HALF and HALF_VECTOR (R16G16B16A16_FLOAT, R16G16_FLOAT): the trees' meshes.
constexpr std::array<uint32_t, 2> HALF_FORMATS = {10, 34};

// How an instance's rows turn a kept direction or vector.
enum class Turn : uint8_t {
  BY_ROWS,  // kept as the first instance's rows turned it: a placed copy's rows turn it on, as its positions
  NONE,     // kept as the mesh has it, and the game hands it out so
  // Kept as the mesh has it: the game sums the instance's rows (its INSTANCE words 0-11) by its components, then normalizes.
  BACK_BY_ROWS,
  // As BY_ROWS, then the blades' shrink out again: the placed copies' rows carry it (rt_rows_grass), the game's normal does
  // not. With v the vector the rows turned: v + (VERTEX word GRASS_BUILT_SHRINK / INSTANCE word GRASS_SHRINK - 1) x
  // dot(INSTANCE words GRASS_INVERSE_UP on, v) x INSTANCE words GRASS_UP on, then normalized.
  GRASS,
  // Kept as the mesh has it, turned at the hit by the instance's own rows (INSTANCE words OWN_ROWS on, three times four: each
  // component is the dot product of a row and the vector with its fourth number, 0 for CODES), as RTXPT turns a mesh's normal
  // by its instance's transform (DonutGeometryHelpers.hlsli:216) and Remix a game's own (surface_interaction.slangh:269-279).
  // CODES: each corner normalized before the three are weighted, as the game's vertex shaders do; HALF_VECTOR: not. The trees'
  // too: a tree stands upright and the game turns its normal by the rows along the ground, so the rows that place its shape
  // (SceneShader::upright_rows_shader) are not its normal's.
  OWN_ROWS,
  // OWN_ROWS for an instance whose 16 words are full: the rows are the rows version's first three outputs (motion_row0-2), kept
  // beside its words. Never the placement's matrix: that is these rows x the inverse of the first copy's.
  ROWS_BESIDE,
};

constexpr uint8_t OWN_ROWS = 4;  // INSTANCE, 12 words
constexpr uint8_t GRASS_BUILT_SHRINK = 2;  // VERTEX: of the copy the mesh was captured from
constexpr uint8_t GRASS_SHRINK = 1;        // INSTANCE, as the two below
constexpr uint8_t GRASS_UP = 4;            // the second column of the game's rows, 3 words
constexpr uint8_t GRASS_INVERSE_UP = 8;    // the second row of their inverse, 3 words

// Encoding::VECTOR's lengths, 21 bits each from the lowest bit up: a float's bits without its sign and lowest 10 (rounded).
constexpr uint8_t LENGTHS_WORD = 2;

struct Input {
  std::string_view semantic;
  uint8_t index = 0;
  uint8_t first = 0;  // component
  uint8_t count = 0;  // components
  Source source = Source::VERTEX;
  uint8_t word = 0;  // VERTEX: of VERTEX_WORDS; INSTANCE: of INSTANCE_WORDS
  Encoding encoding = Encoding::FLOAT;
  uint8_t byte = 0;             // UNORM8, HALF (0 or 2)
  uint8_t length = 0;           // VECTOR: 0 to 2
  Turn turn = Turn::BY_ROWS;    // DIRECTION and the vectors
};

// The families that share a vertex shader's outputs.
enum class Layout : uint8_t {
  NONE,  // water, sky, terrain (its bake), projected decals, particles, the editor's
  RIGID,
  BLEND,
  BRANCH,
  LEAF,
  UNIT,
  GRASS,
  CLOTH,
  SAIL,
  ROPE,
  IMPOSTER,
  BILLBOARD,
  CAMPAIGN_VEGETATION,
  CAMPAIGN_TREE,
  WATER,  // no values of its corners (rt_water.hpp); LayoutOf never says it, the draw does
};
constexpr size_t LAYOUT_COUNT = 15;

// NORMAL0 (the instance's colour): the Tessellation's domain shader (0x1C0B3B3A, after 0x9AEE504E) has no such output, so a
// tessellated object's is 0 at a hit too.
constexpr auto RIGID_INPUTS = std::to_array<Input>({
    {.semantic = "TEXCOORD", .index = 1, .count = 4, .word = 0},
    {.semantic = "COLOR", .index = 2, .count = 4, .word = 4, .encoding = Encoding::UNORM8},
    {.semantic = "TEXCOORD", .index = 2, .count = 3, .word = 5, .encoding = Encoding::CODES, .turn = Turn::ROWS_BESIDE},
    {.semantic = "TEXCOORD", .index = 3, .count = 3, .word = 6, .encoding = Encoding::CODES, .turn = Turn::ROWS_BESIDE},
    {.semantic = "TEXCOORD", .index = 4, .count = 3, .word = 7, .encoding = Encoding::CODES, .turn = Turn::ROWS_BESIDE},
    {.semantic = "TEXCOORD", .index = 5, .count = 4, .source = Source::INSTANCE, .word = 0},
    {.semantic = "TEXCOORD", .index = 6, .count = 4, .source = Source::INSTANCE, .word = 4},
    {.semantic = "TEXCOORD", .index = 7, .count = 4, .source = Source::INSTANCE, .word = 8},
    {.semantic = "NORMAL", .index = 0, .count = 4, .source = Source::INSTANCE, .word = 12},
    {.semantic = "TEXCOORD", .index = 0, .count = 3, .source = Source::POSITION},
    {.semantic = "COLOR", .index = 1, .count = 3, .source = Source::SCREEN},
    {.semantic = "POSITION", .index = 1, .count = 1, .source = Source::OBJECT_ID},
});

// rigidtextureblend, rigidtextureblendwind: COLOR0-3 are the UV in eight textures' own frames.
constexpr auto BLEND_INPUTS = std::to_array<Input>({
    {.semantic = "TEXCOORD", .index = 4, .count = 2, .word = 0},
    {.semantic = "TEXCOORD", .index = 5, .count = 1, .word = 4, .encoding = Encoding::UNORM8, .byte = 3},
    {.semantic = "TEXCOORD", .index = 5, .first = 1, .count = 1, .word = 4, .encoding = Encoding::UNORM8, .byte = 0},
    {.semantic = "TEXCOORD", .index = 1, .count = 3, .word = 5, .encoding = Encoding::CODES, .turn = Turn::OWN_ROWS},
    {.semantic = "TEXCOORD", .index = 2, .count = 3, .word = 6, .encoding = Encoding::CODES, .turn = Turn::OWN_ROWS},
    {.semantic = "TEXCOORD", .index = 3, .count = 3, .word = 7, .encoding = Encoding::CODES, .turn = Turn::OWN_ROWS},
    {.semantic = "TEXCOORD", .index = 5, .first = 2, .count = 2, .source = Source::INSTANCE, .word = 0},
    {.semantic = "COLOR", .index = 0, .count = 4, .source = Source::DERIVED},
    {.semantic = "COLOR", .index = 1, .count = 4, .source = Source::DERIVED},
    {.semantic = "COLOR", .index = 2, .count = 4, .source = Source::DERIVED},
    {.semantic = "COLOR", .index = 3, .count = 4, .source = Source::DERIVED},
    {.semantic = "TEXCOORD", .index = 0, .count = 3, .source = Source::POSITION},
});

constexpr auto BRANCH_INPUTS = std::to_array<Input>({
    {.semantic = "TEXCOORD", .index = 1, .count = 2, .word = 0, .encoding = Encoding::HALF},
    {.semantic = "TEXCOORD", .index = 2, .count = 3, .word = 1, .encoding = Encoding::HALF_VECTOR, .turn = Turn::OWN_ROWS},
    {.semantic = "TEXCOORD", .index = 3, .count = 3, .word = 3, .encoding = Encoding::HALF_VECTOR, .turn = Turn::OWN_ROWS},
    {.semantic = "TEXCOORD", .index = 4, .count = 3, .word = 5, .encoding = Encoding::HALF_VECTOR, .turn = Turn::OWN_ROWS},
    {.semantic = "TEXCOORD", .index = 5, .first = 2, .count = 1, .source = Source::INSTANCE, .word = 2},
    {.semantic = "TEXCOORD", .index = 0, .count = 3, .source = Source::POSITION},
    {.semantic = "POSITION", .index = 1, .count = 1, .source = Source::OBJECT_ID},
});

constexpr auto LEAF_INPUTS = std::to_array<Input>({
    {.semantic = "TEXCOORD", .index = 1, .count = 2, .word = 0, .encoding = Encoding::HALF},
    {.semantic = "TEXCOORD", .index = 3, .first = 3, .count = 1, .word = 7, .encoding = Encoding::HALF},
    {.semantic = "TEXCOORD", .index = 2, .count = 3, .word = 1, .encoding = Encoding::HALF_VECTOR, .turn = Turn::OWN_ROWS},
    {.semantic = "TEXCOORD", .index = 3, .count = 3, .word = 3, .encoding = Encoding::HALF_VECTOR, .turn = Turn::OWN_ROWS},
    {.semantic = "TEXCOORD", .index = 4, .count = 3, .word = 5, .encoding = Encoding::HALF_VECTOR, .turn = Turn::OWN_ROWS},
    {.semantic = "TEXCOORD", .index = 1, .first = 2, .count = 1, .source = Source::INSTANCE, .word = 0},
    {.semantic = "TEXCOORD", .index = 2, .first = 3, .count = 1, .source = Source::INSTANCE, .word = 1},
    {.semantic = "TEXCOORD", .index = 5, .first = 3, .count = 1, .source = Source::INSTANCE, .word = 2},
    {.semantic = "TEXCOORD", .index = 0, .count = 3, .source = Source::POSITION},
    {.semantic = "POSITION", .index = 1, .count = 1, .source = Source::OBJECT_ID},
});

// Skinned: TEXCOORD8.x (how much of a cut limb is left) is the dismemberment builds', 1 in the others. One UV set, handed
// out three times.
constexpr auto UNIT_INPUTS = std::to_array<Input>({
    {.semantic = "TEXCOORD", .index = 1, .count = 2, .word = 0},
    {.semantic = "TEXCOORD", .index = 1, .first = 2, .count = 2, .word = 0},
    {.semantic = "TEXCOORD", .index = 4, .count = 2, .word = 0},
    {.semantic = "TEXCOORD", .index = 8, .count = 1, .word = 4},
    {.semantic = "TEXCOORD", .index = 2, .count = 3, .word = 5, .encoding = Encoding::VECTOR, .length = 0},
    {.semantic = "TEXCOORD", .index = 3, .count = 3, .word = 6, .encoding = Encoding::VECTOR, .length = 1},
    {.semantic = "TEXCOORD", .index = 5, .count = 3, .word = 7, .encoding = Encoding::VECTOR, .length = 2},
    {.semantic = "TEXCOORD", .index = 6, .count = 3, .source = Source::INSTANCE, .word = 0},
    {.semantic = "TEXCOORD", .index = 7, .count = 3, .source = Source::INSTANCE, .word = 4},
    {.semantic = "TEXCOORD", .index = 4, .first = 2, .count = 1, .source = Source::INSTANCE, .word = 7},
    {.semantic = "TEXCOORD", .index = 8, .first = 2, .count = 1, .source = Source::INSTANCE, .word = 8},
    {.semantic = "TEXCOORD", .index = 9, .count = 2, .source = Source::INSTANCE, .word = 9},
    {.semantic = "POSITION", .index = 1, .count = 4, .source = Source::INSTANCE, .word = 12},
    {.semantic = "TEXCOORD", .index = 0, .count = 3, .source = Source::POSITION},
    {.semantic = "POSITION", .index = 2, .first = 2, .count = 1, .source = Source::OBJECT_ID},
});

constexpr auto GRASS_INPUTS = std::to_array<Input>({
    {.semantic = "TEXCOORD", .index = 1, .count = 2, .word = 0},
    {.semantic = "COLOR", .index = 0, .first = 3, .count = 1, .word = 4},
    {.semantic = "TEXCOORD", .index = 2, .count = 3, .word = 5, .encoding = Encoding::FLOAT_VECTOR, .turn = Turn::GRASS},
    {.semantic = "TEXCOORD", .index = 6, .first = 3, .count = 1, .source = Source::INSTANCE, .word = 0},
    {.semantic = "TEXCOORD", .index = 0, .count = 3, .source = Source::POSITION},
});

constexpr auto CLOTH_INPUTS = std::to_array<Input>({
    {.semantic = "TEXCOORD", .index = 3, .count = 2, .word = 0},
    {.semantic = "TEXCOORD", .index = 2, .count = 3, .word = 5, .encoding = Encoding::FLOAT_VECTOR},
    {.semantic = "TEXCOORD", .index = 1, .count = 3, .source = Source::POSITION},
});

// Its one length needs LENGTHS_WORD alone, not the word after it. A sail with an emblem too (sailsymbol: the same cloth, its
// cut-out and colours from the same inputs): the hit shows the cloth, without what draws the emblem over it, the symbol map's
// UV (TEXCOORD3.zw) and colour (COLOR1), 5 words more than there is room for.
constexpr auto SAIL_INPUTS = std::to_array<Input>({
    {.semantic = "TEXCOORD", .index = 3, .count = 2, .word = 0},
    {.semantic = "TEXCOORD", .index = 4, .first = 2, .count = 1, .word = 3},  // the scroll: the plain sails'
    {.semantic = "TEXCOORD", .index = 4, .first = 3, .count = 1, .word = 3},  // and, one component on, the emblem sails'
    {.semantic = "COLOR", .index = 0, .count = 1, .word = 4},
    {.semantic = "COLOR", .index = 0, .first = 1, .count = 2, .word = 6},
    {.semantic = "TEXCOORD", .index = 2, .count = 3, .word = 5, .encoding = Encoding::VECTOR, .length = 0},
    {.semantic = "TEXCOORD", .index = 1, .count = 3, .source = Source::POSITION},
});

// A ribbon as the game turned it to the camera. TEXCOORD6.w: 0 for the ropes the CPU moves (no instances).
constexpr auto ROPE_INPUTS = std::to_array<Input>({
    {.semantic = "TEXCOORD", .index = 3, .count = 2, .word = 0},
    {.semantic = "TEXCOORD", .index = 0, .count = 3, .word = 5, .encoding = Encoding::DIRECTION},
    {.semantic = "TEXCOORD", .index = 1, .count = 3, .word = 6, .encoding = Encoding::DIRECTION},
    {.semantic = "TEXCOORD", .index = 2, .count = 3, .word = 7, .encoding = Encoding::DIRECTION},
    {.semantic = "TEXCOORD", .index = 6, .first = 3, .count = 1, .source = Source::INSTANCE, .word = 0},
    {.semantic = "TEXCOORD", .index = 5, .count = 3, .source = Source::POSITION},
});

// No normal among them: the pixel shader writes the picture's view direction (camera_VS_PS.view's third axis, turned back). A
// hit takes the captured card's own facing, toward the sun, never the frame's view.
constexpr auto IMPOSTER_INPUTS = std::to_array<Input>({
    {.semantic = "TEXCOORD", .index = 1, .count = 2, .word = 0},
    {.semantic = "TEXCOORD", .index = 6, .count = 4, .word = 2},
    {.semantic = "TEXCOORD", .index = 7, .count = 2, .word = 6},
    {.semantic = "TEXCOORD", .index = 2, .count = 3, .source = Source::POSITION},
});

// The captured card faces the sun, the game's the camera: TEXCOORD0 (the card's right and front, x and z of each) and
// TEXCOORD1.zw (which of the atlas's four views, and how far toward the next) are the captured card's own.
constexpr auto BILLBOARD_INPUTS = std::to_array<Input>({
    {.semantic = "TEXCOORD", .index = 1, .count = 4, .word = 0},
    {.semantic = "TEXCOORD", .index = 0, .count = 4, .word = 4},
    {.semantic = "TEXCOORD", .index = 2, .first = 3, .count = 1, .source = Source::INSTANCE, .word = 0},
    {.semantic = "TEXCOORD", .index = 3, .count = 2, .source = Source::INSTANCE, .word = 1},
    {.semantic = "TEXCOORD", .index = 4, .first = 2, .count = 1, .source = Source::INSTANCE, .word = 3},
    {.semantic = "TEXCOORD", .index = 2, .count = 3, .source = Source::POSITION},
});

// Captured standing, its normal too: the game leans each plant by the camera's height over it (17 degrees for a camera 60 units
// up that sees it at 45 degrees). There a hit and the picture differ by design, as for The Dawnless Days' far trees.
constexpr auto CAMPAIGN_VEGETATION_INPUTS = std::to_array<Input>({
    {.semantic = "TEXCOORD", .index = 0, .first = 3, .count = 1, .word = 0},
    {.semantic = "TEXCOORD", .index = 1, .first = 3, .count = 1, .word = 1},
    {.semantic = "TEXCOORD", .index = 1, .count = 3, .word = 5, .encoding = Encoding::FLOAT_VECTOR},
    {.semantic = "TEXCOORD", .index = 0, .count = 3, .source = Source::POSITION},
});

constexpr auto CAMPAIGN_TREE_INPUTS = std::to_array<Input>({
    {.semantic = "TEXCOORD", .index = 1, .count = 2, .word = 0},
    {.semantic = "TEXCOORD", .index = 2, .count = 3, .word = 5, .encoding = Encoding::CODES, .turn = Turn::NONE},
    {.semantic = "TEXCOORD", .index = 3, .count = 3, .word = 6, .encoding = Encoding::CODES, .turn = Turn::BACK_BY_ROWS},
    {.semantic = "TEXCOORD", .index = 4, .count = 3, .word = 7, .encoding = Encoding::CODES, .turn = Turn::BACK_BY_ROWS},
    {.semantic = "TEXCOORD", .index = 0, .count = 3, .source = Source::POSITION},
    // The view direction and the distance to the camera: the ray's own at a hit.
    {.semantic = "TEXCOORD", .index = 6, .count = 4, .source = Source::POSITION},
});

// Each layout's inputs, by Layout.
constexpr std::array<std::span<const Input>, LAYOUT_COUNT> LAYOUT_INPUTS = {{
    {},
    RIGID_INPUTS,
    BLEND_INPUTS,
    BRANCH_INPUTS,
    LEAF_INPUTS,
    UNIT_INPUTS,
    GRASS_INPUTS,
    CLOTH_INPUTS,
    SAIL_INPUTS,
    ROPE_INPUTS,
    IMPOSTER_INPUTS,
    BILLBOARD_INPUTS,
    CAMPAIGN_VEGETATION_INPUTS,
    CAMPAIGN_TREE_INPUTS,
}};
static_assert([] {
  for (size_t layout = 0; layout < LAYOUT_COUNT; ++layout) {
    if (std::ranges::any_of(LAYOUT_INPUTS[layout], [](const Input& input) { return input.turn == Turn::ROWS_BESIDE; }) != (layout == MATERIAL_LAYOUT_RIGID)) return false;
  }
  return true;
}());

// Whether a layout's corner words are the mesh's own, whichever of its instances streams them: its rows turned none of them. Not asked of IMPOSTER and
// BILLBOARD, whose words are the captured card's: nothing of theirs is placed.
constexpr bool OwnCorners(Layout layout) {
  return std::ranges::none_of(LAYOUT_INPUTS[static_cast<size_t>(layout)], [](const Input& input) {
    return input.source == Source::VERTEX
           && (input.turn == Turn::GRASS
               || (input.turn == Turn::BY_ROWS && input.encoding != Encoding::FLOAT && input.encoding != Encoding::UNORM8 && input.encoding != Encoding::HALF));
  });
}
static_assert(OwnCorners(Layout::RIGID) && OwnCorners(Layout::BLEND) && OwnCorners(Layout::BRANCH) && OwnCorners(Layout::LEAF) && OwnCorners(Layout::CAMPAIGN_TREE));
static_assert(!OwnCorners(Layout::GRASS) && !OwnCorners(Layout::CAMPAIGN_VEGETATION));

// The vertex inputs that the layouts' CODES, UNORM8 and HALF words are made of (rt_capture_*_values), with the formats those keep.
struct PackedInput {
  Layout layout = Layout::NONE;
  std::string_view semantic;
  uint32_t index = 0;
  std::span<const uint32_t> formats;
};
constexpr auto PACKED_INPUTS = std::to_array<PackedInput>({
    {Layout::RIGID, "COLOR", 0, CODE_FORMATS},
    {Layout::RIGID, "NORMAL", 0, CODE_FORMATS},
    {Layout::RIGID, "NORMAL", 1, CODE_FORMATS},
    {Layout::RIGID, "NORMAL", 2, CODE_FORMATS},
    {Layout::BLEND, "COLOR", 0, CODE_FORMATS},
    {Layout::BLEND, "NORMAL", 0, CODE_FORMATS},
    {Layout::BLEND, "NORMAL", 1, CODE_FORMATS},
    {Layout::BLEND, "NORMAL", 2, CODE_FORMATS},
    {Layout::BRANCH, "POSITION", 2, HALF_FORMATS},
    {Layout::BRANCH, "POSITION", 3, HALF_FORMATS},
    {Layout::BRANCH, "POSITION", 4, HALF_FORMATS},
    {Layout::BRANCH, "POSITION", 5, HALF_FORMATS},
    {Layout::LEAF, "POSITION", 2, HALF_FORMATS},
    {Layout::LEAF, "POSITION", 3, HALF_FORMATS},
    {Layout::LEAF, "POSITION", 4, HALF_FORMATS},
    {Layout::LEAF, "POSITION", 5, HALF_FORMATS},
    {Layout::LEAF, "POSITION", 7, HALF_FORMATS},
    {Layout::CAMPAIGN_TREE, "NORMAL", 0, CODE_FORMATS},
    {Layout::CAMPAIGN_TREE, "NORMAL", 1, CODE_FORMATS},
    {Layout::CAMPAIGN_TREE, "NORMAL", 2, CODE_FORMATS},
});

constexpr Layout LayoutOf(Family family) {
  switch (family) {
    case Family::OCEAN:
    case Family::OCEAN2:
    case Family::WATERPLANE:
    case Family::RIGIDRIVER:
    case Family::SKYDOME:
    case Family::RIGIDTERRAIN:
    case Family::RIGIDPROJECTEDDECAL:
    case Family::PARTICLE_VFX_SIMULATION:
    case Family::PARTICLE_VFX_SPAWN:
    case Family::EDITORDYNAMICGEOMETRY:   return Layout::NONE;
    case Family::RIGIDTEXTUREBLEND:
    case Family::RIGIDTEXTUREBLENDWIND:   return Layout::BLEND;
    case Family::RIGIDBRANCH_V3:
    case Family::RIGIDBRANCHCOMMON_V3:    return Layout::BRANCH;
    case Family::RIGIDLEAF_V3:
    case Family::RIGIDLEAFCOMMON_V3:      return Layout::LEAF;
    case Family::WEIGHTED:
    case Family::WEIGHTEDCLOTH:
    case Family::WEIGHTEDCOMMON:
    case Family::WEIGHTEDWITHBLOOD:
    case Family::WEIGHTEDWITHBURN:
    case Family::WEIGHTEDWITHDECAL:
    case Family::WEIGHTEDWITHDECALBLOOD:
    case Family::WEIGHTEDWITHDECALBURN:
    case Family::WEIGHTEDWITHDECALDIRT:
    case Family::WEIGHTEDWITHDECALDIRTBLOOD:
    case Family::WEIGHTEDWITHDECALDIRTBURN:
    case Family::WEIGHTEDWITHDIRT:
    case Family::WEIGHTEDWITHDIRTBLOOD:
    case Family::WEIGHTEDWITHDIRTBURN:    return Layout::UNIT;
    case Family::RIGIDGRASS:              return Layout::GRASS;
    case Family::CLOTH:                   return Layout::CLOTH;
    case Family::SAIL:
    case Family::SAILSYMBOL:              return Layout::SAIL;
    case Family::ROPE:                    return Layout::ROPE;
    case Family::IMPOSTER:                return Layout::IMPOSTER;
    case Family::RIGIDTREEBILLBOARD:      return Layout::BILLBOARD;
    case Family::RIGIDCAMPAIGNVEGETATION: return Layout::CAMPAIGN_VEGETATION;
    case Family::RIGIDCAMPAIGNTREES:      return Layout::CAMPAIGN_TREE;
    default:                              return Layout::RIGID;  // rigidcommon's outputs: the rigid objects' and the rocks'
  }
}

}  // namespace twattila::rt_material
