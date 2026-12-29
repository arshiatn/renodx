/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>

#include "battle_step.hpp"
#include "loader_api.h"
#include "plugin_block.h"
#include "sites.h"

// The ground's tiles, told to the add-on before the game draws them: which tile each instance is, and the box of its mesh.
// The add-on keeps the tiles that no longer follow the camera for the rays (NVIDIA's form: a still thing is one structure,
// built once and kept; RTX Remix rtx_draw_call_tracker.cpp:563-598), and a draw alone tells neither.
//
// Two functions draw all ground of a battle: PLAIN (the tiles of the height map, and the sea floor) and CUSTOM (cliffs and
// other models). Each gets a list of tiles, copies 48 bytes of each into a vertex buffer in the list's order and draws every
// run of neighbours with one mesh as instances. The hook reads the same list before the call. It never reads the vertex
// buffer (memory of the card).
namespace twattila::attila64_plugin::ground_tiles {

using battle_step::At;

inline constexpr uint32_t PLAIN = 0x32eae60;
inline constexpr uint32_t CUSTOM = 0x32e79d0;
inline constexpr uint32_t HOOK_BYTES = 5;
inline constexpr size_t TILE_LIMIT = 4096;

// The list, a tile of it, and its mesh, as the two functions read them.
inline constexpr size_t LIST_COUNT = 0x4;
inline constexpr size_t LIST_TILES = 0x8;
inline constexpr size_t TILE_ROW = 0x0;
inline constexpr size_t TILE_NUMBER = 0x30;
inline constexpr size_t TILE_MESH = 0x34;  // not aligned
inline constexpr size_t MESH_BOX_SET = 0x28;  // 1 once the file's box is written, while the mesh loads
inline constexpr size_t MESH_BOX = 0x2c;      // three floats low, three high
inline constexpr size_t MESH_GEOMETRY = 0x50;
inline constexpr size_t GEOMETRY_VERTICES = 0x18;
inline constexpr size_t VERTICES_COUNT = 0x28;
inline constexpr size_t GEOMETRY_INDICES = 0x20;
inline constexpr size_t INDICES_FIRST = 0x8;
inline constexpr size_t INDICES_COUNT = 0xc;
// The view's own answer to what it draws: 0 is a shadow map.
inline constexpr size_t VIEW_KIND_SLOT = 0x80 / sizeof(void*);
inline constexpr uint32_t VIEW_SHADOW_MAP = 0;

// Both functions behind the hooks' bytes, the place that writes a mesh's box, and the draw of a run: a mesh without
// vertices or indices uses up its rows and draws nothing.
inline constexpr std::array<battle_step::CodeRange, 4> CODE_RANGES = {{
    {.address = PLAIN + HOOK_BYTES, .length = 0x303, .hash = 0x9a6e31de99538e93},
    {.address = CUSTOM + HOOK_BYTES, .length = 0x314, .hash = 0xc15f40cf65567c5c},
    {.address = 0x3422ce0, .length = 0x22, .hash = 0x0cb5ef31661ebbbe},
    {.address = 0x311c440, .length = 0x40, .hash = 0x3ec4a8150503019b},
}};

// The two sites, outside SITES like the block pools' (sites.h): written by a step of their own in main.cpp.
inline constexpr Site PLAIN_SITE = {
    .address = PLAIN,
    .length = HOOK_BYTES,
    .row = ROW_GAME_CODE,
    .kind = SITE_HOOK,
    .window = {
        0x5b, 0x41, 0x5c, 0x41, 0x5d, 0x41, 0x5e, 0x41, 0x5f, 0x5d, 0xc3, 0x0f, 0x1f, 0x44, 0x00, 0x00,
        0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x53, 0x48, 0x81, 0xec, 0xc8, 0x00, 0x00,
        0x00, 0x49, 0x89, 0xf7, 0x49,
    },
};
inline constexpr Site CUSTOM_SITE = {
    .address = CUSTOM,
    .length = HOOK_BYTES,
    .row = ROW_GAME_CODE,
    .kind = SITE_HOOK,
    .window = {
        0x40, 0x88, 0xb7, 0xd8, 0x0b, 0x00, 0x00, 0xc3, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x53, 0x48, 0x81, 0xec, 0xb8, 0x00, 0x00,
        0x00, 0x49, 0x89, 0xce, 0x48,
    },
};
static_assert(std::ranges::none_of(SITES, [](const Site& site) {
  return std::ranges::any_of(CODE_RANGES, [&site](const battle_step::CodeRange& range) {
    return site.address < range.address + range.length + SITE_MARGIN
           && site.address + site.length + SITE_MARGIN + HOOK_BYTES > range.address;
  });
}), "no site of SITES inside or beside the ground's code");

using DrawFn = void(ATTILA64_GAME_CALL*)(void* node, void* context, void* view, const uint8_t* list);

struct State {
  std::atomic<bool> start_pending = false;  // both hooks are in and no game start has checked the code yet
  std::atomic<bool> on = false;
  DrawFn plain = nullptr;
  DrawFn custom = nullptr;
  // Whoever holds `in_use` owns `tiles` (344 KB, so not a thread's own): a second caller meanwhile hands nothing over.
  std::atomic<bool> in_use = false;
  std::array<GroundTile, TILE_LIMIT> tiles = {};
};
static State state;

[[nodiscard]] static bool CheckGameCode(const LoaderApi& loader) noexcept {
  return battle_step::CheckCodeRanges(CODE_RANGES, {}, "renodx_attila64: ground tiles: game code differs (%#x+%#x)", loader);
}

// The tiles of `list` that the game will draw, in its order; 0 when they are more than `tiles` holds.
[[nodiscard]] static uint32_t Read(const uint8_t* list, bool custom, std::span<GroundTile> tiles) noexcept {
  const auto listed = *reinterpret_cast<const uint32_t*>(list + LIST_COUNT);
  if (listed > tiles.size()) return 0;
  const auto* const items = *reinterpret_cast<const uint8_t* const* const*>(list + LIST_TILES);
  uint32_t count = 0;
  for (uint32_t index = 0; index < listed; ++index) {
    const uint8_t* mesh = nullptr;
    std::memcpy(&mesh, items[index] + TILE_MESH, sizeof(mesh));
    const auto* const geometry = *reinterpret_cast<const uint8_t* const*>(mesh + MESH_GEOMETRY);
    if (geometry == nullptr) continue;
    const auto* const vertices = *reinterpret_cast<const uint8_t* const*>(geometry + GEOMETRY_VERTICES);
    const auto* const indices = *reinterpret_cast<const uint8_t* const*>(geometry + GEOMETRY_INDICES);
    if (vertices == nullptr || indices == nullptr) continue;
    if (*reinterpret_cast<const uint32_t*>(vertices + VERTICES_COUNT) == 0) continue;

    GroundTile& tile = tiles[count];
    tile.index_count = *reinterpret_cast<const uint32_t*>(indices + INDICES_COUNT);
    if (tile.index_count == 0) continue;
    ++count;
    tile.first_index = *reinterpret_cast<const uint32_t*>(indices + INDICES_FIRST);
    std::memcpy(tile.row, items[index] + TILE_ROW, sizeof(tile.row));
    std::memcpy(&tile.tile, items[index] + TILE_NUMBER, sizeof(tile.tile));

    constexpr float FAR_AWAY = std::numeric_limits<float>::infinity();
    if (mesh[MESH_BOX_SET] != 1) {
      // Nothing is known about where it lies: a box without an end is never far from the camera.
      tile.low_x = tile.low_z = -FAR_AWAY;
      tile.high_x = tile.high_z = FAR_AWAY;
      continue;
    }
    tile.low_x = tile.low_z = FAR_AWAY;
    tile.high_x = tile.high_z = -FAR_AWAY;
    std::array<std::array<float, 3>, 2> box = {};
    std::memcpy(box.data(), mesh + MESH_BOX, sizeof(box));
    for (uint32_t corner = 0; corner < 8; ++corner) {
      std::array<float, 3> place = {box[corner & 1][0], box[(corner >> 1) & 1][1], box[corner >> 2][2]};
      if (custom) {
        // As the custom tiles' vertex shader does before the 48 bytes.
        place[1] *= 2.f;
        place[2] *= -1.f;
      }
      const float* const row = tile.row;
      const float x = (row[0] * place[0]) + (row[1] * place[1]) + (row[2] * place[2]) + row[3];
      const float z = (row[8] * place[0]) + (row[9] * place[1]) + (row[10] * place[2]) + row[11];
      tile.low_x = std::min(tile.low_x, x);
      tile.low_z = std::min(tile.low_z, z);
      tile.high_x = std::max(tile.high_x, x);
      tile.high_z = std::max(tile.high_z, z);
    }
  }
  return count;
}

// `tell(tiles, count)` before the game's draws of these tiles, and with (nullptr, 0) after them.
template <typename Tell>
static void Run(DrawFn original, void* node, void* context, void* view, const uint8_t* list, bool custom, const Tell& tell) {
  using ViewKindFn = uint32_t(ATTILA64_GAME_CALL*)(void* view);
  const uint32_t kind = (*reinterpret_cast<const ViewKindFn* const*>(view))[VIEW_KIND_SLOT](view);
  const bool owned = kind != VIEW_SHADOW_MAP && !state.in_use.exchange(true, std::memory_order_acquire);
  const uint32_t count = (owned ? Read(list, custom, state.tiles) : 0);
  if (count != 0) {
    tell(state.tiles.data(), count);
  }
  original(node, context, view, list);
  if (count != 0) {
    tell(nullptr, 0);
  }
  if (owned) {
    state.in_use.store(false, std::memory_order_release);
  }
}

}  // namespace twattila::attila64_plugin::ground_tiles
