/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Far trees in the rays (R-2584): what the add-on (tree_species.hpp) hands the helper of each tree a far card stands for, its
// finest trunk and leaves out of the player's own packs, one tree a turn; and what the helper says of each tree. A mapping of its
// own beside the bridge's, as the hit materials' textures' is (hit_textures.h): hosts and helpers without it stay as they are.
#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace twattila::tree_species {

constexpr uint32_t BLOCK_VERSION = 2;
constexpr uint32_t MAX_SPECIES = 512;  // a (tree, season); number 0: none
constexpr uint32_t MAX_BARKS = 3;
constexpr uint32_t MAX_BANDS = 14;      // of the leaves, by their crown value
constexpr uint32_t MAX_MATERIALS = 16;  // NVIDIA's 4-bit material number [NV: ommlod_gpu_types.h:107-117]
constexpr uint32_t DATA_BYTES = 1u << 20u;  // the largest tree of the game's packs: 7,686 triangles, about 0.7 MB

// The helper's word on a tree. It can go back to STATE_NONE at any time (the baked card was let go of): the add-on reads it each
// frame and never remembers it. A tree that comes under a number the helper has one of already takes that one's place, whatever its state
// (a new scene, a device made again: other trees under the numbers; pictures that were let go of: the same tree with other ids).
enum State : uint32_t {
  STATE_NONE,     // it has nothing: the add-on sends the tree when its card is drawn
  STATE_READ,     // it has the mesh, the bake is to come
  STATE_BAKED,    // its cards stand in for it
  STATE_REFUSED,  // no bake for it: today's sun card
};

// A corner beside its place, byte for byte what NVIDIA's bake reads [NV: ommlod_omm_bake.hlsl:97-101 VertexTexcoordNormal, :749-755;
// forest_dx12.cpp:66-69].
struct Attributes {
  uint32_t normal = 0;  // two 16-bit octahedral halves [NV: ommlod_omm_bake.hlsl:295-330 compressUnitVecBits]
  uint32_t uv = 0;      // two half floats, u in the low 16 bits: the file's own
};

// The mesh of one tree. Its data: `vertices` places (3 floats, metres, y up), as many Attributes, `indices` 32-bit indices (the
// trunk's triangles first), a byte a triangle with its material: bark 0 to `barks` - 1, then the leaves' bands, then three bytes a triangle: its
// corners' crown values between the leaves' least (0) and most (255), 0 for bark (NVIDIA's bake reads 32 bits a triangle,
// ommlod_omm_bake.hlsl:738-742: the helper puts the four bytes into them).
struct Head {
  uint64_t tree = 0;  // of the file's bytes
  uint32_t species = 0;
  uint32_t vertices = 0;
  uint32_t indices = 0;
  uint32_t trunk_triangles = 0;
  std::array<float, 3> box_low = {};  // over the corners its triangles use
  std::array<float, 3> box_high = {};
  uint32_t barks = 0;
  uint32_t bands = 0;
  uint32_t leaf_texture = 0;  // hit_textures.h ids; 0: none (a tree without leaves)
  float leaf_cutoff = 0.5f;
  std::array<uint32_t, MAX_BARKS> bark_textures = {};
  std::array<float, MAX_BARKS + 1> uv_a_metre = {};  // bark 0 to 2, the leaves: the area's mean UV density [NV: forest_loader.cpp:661-751]
  std::array<float, MAX_BANDS> band_crowns = {};     // the crown value in each band's middle
  uint32_t reserved = 0;
};

struct Block {
  uint32_t version = BLOCK_VERSION;
  // The add-on writes `head` and `data` only while `taken` equals `sent`, then `sent`; the helper reads them only while it does not, and
  // writes the tree's state BEFORE `taken` (after it the add-on goes by the state, and an old one would bring the tree again).
  uint32_t sent = 0;
  uint32_t taken = 0;
  uint32_t session = 0;  // the helper's, one more with each helper that opened the block (its states start from nothing)
  std::array<uint64_t, MAX_SPECIES> trees = {};  // the add-on's
  std::array<uint32_t, MAX_SPECIES> states = {};  // the helper's
  Head head;
  std::array<uint8_t, DATA_BYTES> data = {};
};
static_assert(sizeof(Attributes) == 8 && sizeof(Head) == 152 && sizeof(Block) == 16 + (12 * MAX_SPECIES) + sizeof(Head) + DATA_BYTES, "the same block in both processes");

// The helper's mesh of a species' cards, beside the add-on's own keys (64-bit hashes).
constexpr uint64_t CardMeshKey(uint32_t species) { return 0x5452454543415244ull ^ species; }

constexpr uint32_t DataBytes(uint32_t vertices, uint32_t indices) { return (vertices * (12u + 8u)) + (indices * 4u) + ((indices / 3u) * 4u); }

inline std::wstring BlockName(uint32_t game_process) { return L"Local\\RenoDX_TW_DLAA_" + std::to_wstring(game_process) + L"_species"; }

}  // namespace twattila::tree_species
